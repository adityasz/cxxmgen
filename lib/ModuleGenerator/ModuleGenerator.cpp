#include "ModuleGenerator/ModuleGenerator.h"

#include <clang/AST/ASTContext.h>
#include <llvm/Support/raw_ostream.h>

#include <format>
#include <ranges>
#include <utility>

thread_local size_t cxxmgen::curr_source_idx = 0;

using namespace cxxmgen;
using namespace clang;
using namespace tooling;

template <typename T>
    requires(
        std::same_as<T, ClassTemplateSpecializationDecl>
        || std::same_as<T, VarTemplateSpecializationDecl>
    )
static NamedDecl *get_primary_template_definition(T *decl)
{ return decl->getSpecializedTemplate()->getTemplatedDecl()->getDefinition(); }

NamespaceScope &NamespaceScope::operator[](StringRef name)
{ return namespace_scope_map[name]; }

void NamespaceScope::write(std::string &content) const
{
	for (const auto &declaration : declarations.keys()) {
		content += declaration;
		content += "\n";
	}
	for (const auto &[name, ns] : namespace_scope_map) {
		content += std::format("namespace {} {{\n", std::string_view(name));
		ns.write(content);
		content += "}\n";
	}
}

ModuleInterfaceGenerator::ModuleInterfaceGenerator(
    std::string                                    header_path,
    std::string                                    module_name,
    DiagnosticsEngine                             &diags,
    std::string                                   &module_content,
    std::string                                   &il_header_content,
    std::span<std::pair<std::string, std::string>> replace_paths,
    bool                                           use_angle_brackets
) :
    header_path(std::move(header_path)),
    module_name(std::move(module_name)),
    diags(diags),
    module_content(module_content),
    il_header_content(il_header_content),
    replace_paths(replace_paths),
    use_angle_brackets(use_angle_brackets)
{
	for (const auto &[from, to] : replace_paths) {
		if (from.empty()) {
			diags.Report(diags.getDiagnosticIDs()->getCustomDiagID(
			    {diag::Severity::Error,
			     std::format("the string to replace with {} is empty", to),
			     DiagnosticIDs::CLASS_ERROR}
			));
			break;
		}
		if (size_t pos = this->header_path.find(from); pos != std::string::npos) {
			this->header_path.replace(pos, from.length(), to);
			break;
		}
	}
}

ModuleInterfaceGenerator::~ModuleInterfaceGenerator() { write(); }

void ModuleInterfaceGenerator::write() const
{
	if (header_path.empty()) {
		diags.Report(diags.getDiagnosticIDs()->getCustomDiagID(
		    {diag::Severity::Error, "header path empty", DiagnosticIDs::CLASS_ERROR}
		));
		return;
	}

	module_content += "module;\n\n#include ";
	if (use_angle_brackets)
		module_content += std::format("<{}>", header_path);
	else
		module_content += std::format("\"{}\"", header_path);
	module_content += std::format("\n\nexport module {};\n\n", module_name);

	module_content += "export {\n";
	exported_global_ns.write(module_content);
	module_content += "}\n";

	if (!declarations.empty()) {
		module_content += "\n";
		for (const auto &declaration : declarations.keys()) {
			module_content += declaration;
			module_content += "\n";
		}
	}

	il_global_ns.write(il_header_content);
}

FindAllSymbolsVisitor::FindAllSymbolsVisitor(
    ModuleInterfaceGenerator &generator,
    const SourceManager      &sm,
    std::string_view          ns_filter,
    bool                      skip_il
) :
    generator(generator),
    sm(sm),
    ns_filter(ns_filter),
    skip_il(skip_il)
{}

void FindAllSymbolsVisitor::add_using_declaration_if_decl_not_in_main_file(
    const NamedDecl *decl
) const
{
	if (!sm.isInMainFile(decl->getLocation()))
		generator.add_using_declaration(decl->getQualifiedNameAsString());
}

bool FindAllSymbolsVisitor::TraverseDecl(Decl *decl)
{
	switch (decl->getKind()) {
	case Decl::Namespace:   return TraverseNamespaceDecl(static_cast<NamespaceDecl *>(decl));
	case Decl::LinkageSpec: return TraverseLinkageSpecDecl(static_cast<LinkageSpecDecl *>(decl));
#define NAMESPACE(CLASS, BASE)
#define LINKAGESPEC(CLASS, BASE)
#define ABSTRACT_DECL(DECL)
#define DECL(CLASS, BASE)                                                                         \
	case Decl::CLASS:                                                                             \
		if (!WalkUpFrom##CLASS##Decl(static_cast<CLASS##Decl *>(decl)))                           \
			return false;                                                                         \
		break;
#include "clang/AST/DeclNodes.inc"


	default: break;
	}
	return true;
}

#define WALKUPFROM_DECL(TYPE, CODE)                                                               \
	bool FindAllSymbolsVisitor::WalkUpFrom##TYPE##Decl(TYPE##Decl *decl)                          \
	{                                                                                             \
		if (decl->isImplicit() || !decl->getQualifiedNameAsString().contains(ns_filter))          \
			return true;                                                                          \
		auto                             q_name = decl->getQualifiedNameAsString();               \
		SmallVector<std::string_view, 4> nested_name_specifier;                                   \
		for (const auto &ns : std::views::split(q_name, std::string_view("::")))                  \
			nested_name_specifier.emplace_back(ns);                                               \
		[[maybe_unused]] const auto enclosing_namespace_specifier =                               \
		    nested_name_specifier | std::views::take(nested_name_specifier.size() - 1);           \
		CODE;                                                                                     \
		return true;                                                                              \
	}

WALKUPFROM_DECL(NamespaceAlias, {
	if (sm.isInMainFile(decl->getLocation())) {
		SmallString<64>           declaration;
		llvm::raw_svector_ostream rso(declaration);
		decl->print(rso);
		declaration += ";";
		generator.export_declaration(enclosing_namespace_specifier, declaration);
	}
})

WALKUPFROM_DECL(TypedefName, {
	if (sm.isInMainFile(decl->getLocation()))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(Var, {
	if (sm.isInMainFile(decl->getLocation())) {
		if (decl->getLinkageInternal() == Linkage::Internal) {
			if (!skip_il) {
				SmallString<256>          declaration;
				llvm::raw_svector_ostream rso(declaration);
				decl->print(rso);
				generator.export_using_declaration<true>(
				    enclosing_namespace_specifier, declaration
				);
			}
		} else {
			generator.export_using_declaration(enclosing_namespace_specifier, q_name);
		}
	}
})

WALKUPFROM_DECL(VarTemplate, {
	if (sm.isInMainFile(decl->getLocation()))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(VarTemplateSpecialization, {
	add_using_declaration_if_decl_not_in_main_file(get_primary_template_definition(decl));
})

WALKUPFROM_DECL(Enum, {
	if (is_interesting_definition(static_cast<TagDecl *>(decl))) {
		if (decl->getDeclName().isEmpty()) {
			for (auto enumerator : decl->enumerators()) {
				generator.export_using_declaration(
				    enclosing_namespace_specifier, enumerator->getQualifiedNameAsString()
				);
			}
		} else {
			generator.export_using_declaration(enclosing_namespace_specifier, q_name);
		}
	}
})

WALKUPFROM_DECL(CXXRecord, {
	if (is_interesting_definition(static_cast<TagDecl *>(decl)))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(CXXMethod, { add_using_declaration_if_decl_not_in_main_file(decl->getParent()); })

WALKUPFROM_DECL(ClassTemplate, {
	if (is_interesting_definition(decl))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(ClassTemplateSpecialization, {
	add_using_declaration_if_decl_not_in_main_file(get_primary_template_definition(decl));
})

WALKUPFROM_DECL(CXXDeductionGuide, {
	if (auto *template_decl = decl->getDeducedTemplate()) {
		if (auto *redecl_template = dyn_cast<RedeclarableTemplateDecl>(template_decl))
			add_using_declaration_if_decl_not_in_main_file(redecl_template->getFirstDecl());
	}
})

WALKUPFROM_DECL(Function, {
	if (auto *primary_template = decl->getPrimaryTemplate()) {
		add_using_declaration_if_decl_not_in_main_file(primary_template->getFirstDecl());
	} else if (sm.isInMainFile(decl->getLocation())) {
		if (decl->isFirstDecl())
			generator.export_using_declaration(enclosing_namespace_specifier, q_name);
		else if (decl->isThisDeclarationADefinition())
			add_using_declaration_if_decl_not_in_main_file(decl->getFirstDecl());
	}
})

WALKUPFROM_DECL(FunctionTemplate, {
	if (auto *deduction_guide = dyn_cast<CXXDeductionGuideDecl>(decl->getTemplatedDecl()))
		WalkUpFromCXXDeductionGuideDecl(deduction_guide);
	else if (sm.isInMainFile(decl->getLocation()) && decl->isFirstDecl())
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(Concept, {
	if (sm.isInMainFile(decl->getLocation()))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(TypeAliasTemplate, {
	if (sm.isInMainFile(decl->getLocation()))
		generator.export_using_declaration(enclosing_namespace_specifier, q_name);
})

#undef WALKUPFROM_DECL

CMGConsumer::CMGConsumer(
    const CompilerInstance                        &ci,
    const fs::path                                &path,
    std::string                                    module_name,
    std::string                                   &module_content,
    std::string                                   &il_header_content,
    std::string_view                               ns_filter,
    std::span<std::pair<std::string, std::string>> replace_paths,
    bool                                           use_angle_brackets,
    bool                                           skip_il
) :
    generator(
        path,
        std::move(module_name),
        ci.getDiagnostics(),
        module_content,
        il_header_content,
        replace_paths,
        use_angle_brackets
    ),
    visitor(generator, ci.getSourceManager(), ns_filter, skip_il)
{}

void CMGConsumer::HandleTranslationUnit(ASTContext &ctx)
{ visitor.TraverseTranslationUnitDecl(ctx.getTranslationUnitDecl()); }

CMGAction::CMGAction(
    std::string_view                               module_name,
    std::string_view                               output_dir,
    std::string                                   &module_content,
    std::string                                   &il_header_content,
    std::string_view                               ns_filter,
    std::span<std::pair<std::string, std::string>> replace_paths,
    bool                                           use_angle_brackets,
    bool                                           skip_il
) :
    module_name(module_name),
    output_dir(output_dir),
    module_content(module_content),
    il_header_content(il_header_content),
    ns_filter(ns_filter),
    replace_paths(replace_paths),
    use_angle_brackets(use_angle_brackets),
    skip_il(skip_il)
{}

std::unique_ptr<ASTConsumer> CMGAction::CreateASTConsumer(CompilerInstance &ci, StringRef path)
{
	fs::path header_path{path.str()};
	return std::make_unique<CMGConsumer>(
	    ci,
	    header_path,
	    !module_name.empty() ? std::string(module_name) : header_path.stem().generic_string(),
	    module_content,
	    il_header_content,
	    ns_filter,
	    replace_paths,
	    use_angle_brackets,
	    skip_il
	);
}

CMGActionFactory::CMGActionFactory(
    std::string                                      module_name,
    std::string                                      ns_filter,
    size_t                                           num_sources,
    std::vector<std::pair<std::string, std::string>> replace_paths,
    bool                                             use_angle_brackets,
    bool                                             create_il_header
) :
    module_name(std::move(module_name)),
    ns_filter(std::move(ns_filter)),
    replace_paths(std::move(replace_paths)),
    use_angle_brackets(use_angle_brackets),
    create_il_header(create_il_header)
{
	module_contents.resize(num_sources);
	il_header_contents.resize(num_sources);
}

CMGActionFactory::~CMGActionFactory() {}

std::unique_ptr<FrontendAction> CMGActionFactory::create()
{
	return std::make_unique<CMGAction>(
	    module_name,
	    output.getValue(),
	    module_contents[curr_source_idx],
	    il_header_contents[curr_source_idx],
	    ns_filter,
	    replace_paths,
	    use_angle_brackets,
	    !create_il_header
	);
}
