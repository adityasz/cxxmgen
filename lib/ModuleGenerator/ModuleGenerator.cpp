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

void NamespaceScope::write(std::string &buf) const
{
	for (const auto &declaration : declarations.keys()) {
		buf += declaration;
		buf += "\n";
	}
	for (const auto &[name, ns] : namespace_scope_map) {
		std::format_to(std::back_inserter(buf), "namespace {} {{\n", std::string_view(name));
		ns.write(buf);
		buf += "}\n";
	}
}

// TODO: Check if a declaration already exists and write an error if it does
NamespaceScope &NamespaceScope::merge(const NamespaceScope &other)
{
	declarations.insert_range(other.declarations);
	for (auto &[name, ns_map] : other.namespace_scope_map)
		namespace_scope_map[name].merge(ns_map);
	return *this;
}

void DeclSink::add_using_declaration(StringRef q_name)
{
	// NamedDecl::getQualifiedNameAsString() does not return a qualified name for
	// declarations in the global namespace
	auto potentially_unq_name = std::string_view(q_name);
	declarations.insert(
	    q_name.contains("::") ? std::format("using {};", potentially_unq_name)
	                          : std::format("using ::{};", potentially_unq_name)
	);
}

DeclSink &DeclSink::merge(const DeclSink &other)
{
	declarations.insert_range(other.declarations);
	exported_global_ns.merge(other.exported_global_ns);
	il_global_ns.merge(other.il_global_ns);
	return *this;
}

DeclVisitor::DeclVisitor(
    DeclSink &generator, const SourceManager &sm, std::string_view ns_filter, bool skip_il
) :
    decl_sink(generator),
    sm(sm),
    ns_filter(ns_filter),
    skip_il(skip_il)
{}

void DeclVisitor::add_using_declaration_if_decl_not_in_main_file(const NamedDecl *decl) const
{
	if (!sm.isInMainFile(decl->getLocation()))
		decl_sink.add_using_declaration(decl->getQualifiedNameAsString());
}

bool DeclVisitor::TraverseDecl(Decl *decl)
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
	bool DeclVisitor::WalkUpFrom##TYPE##Decl(TYPE##Decl *decl)                                    \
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
		decl_sink.export_declaration(enclosing_namespace_specifier, declaration);
	}
})

WALKUPFROM_DECL(TypedefName, {
	if (sm.isInMainFile(decl->getLocation()))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(Var, {
	if (sm.isInMainFile(decl->getLocation())) {
		if (decl->getLinkageInternal() == Linkage::Internal) {
			if (!skip_il) {
				SmallString<256>          declaration;
				llvm::raw_svector_ostream rso(declaration);
				decl->print(rso);
				decl_sink.export_using_declaration<true>(
				    enclosing_namespace_specifier, declaration
				);
			}
		} else {
			decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
		}
	}
})

WALKUPFROM_DECL(VarTemplate, {
	if (sm.isInMainFile(decl->getLocation()))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(VarTemplateSpecialization, {
	add_using_declaration_if_decl_not_in_main_file(get_primary_template_definition(decl));
})

WALKUPFROM_DECL(Enum, {
	if (is_interesting_definition(static_cast<TagDecl *>(decl))) {
		if (decl->getDeclName().isEmpty()) {
			for (auto enumerator : decl->enumerators()) {
				decl_sink.export_using_declaration(
				    enclosing_namespace_specifier, enumerator->getQualifiedNameAsString()
				);
			}
		} else {
			decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
		}
	}
})

WALKUPFROM_DECL(CXXRecord, {
	if (is_interesting_definition(static_cast<TagDecl *>(decl)))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(CXXMethod, { add_using_declaration_if_decl_not_in_main_file(decl->getParent()); })

WALKUPFROM_DECL(ClassTemplate, {
	if (is_interesting_definition(decl))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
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
			decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
		else if (decl->isThisDeclarationADefinition())
			add_using_declaration_if_decl_not_in_main_file(decl->getFirstDecl());
	}
})

WALKUPFROM_DECL(FunctionTemplate, {
	if (auto *deduction_guide = dyn_cast<CXXDeductionGuideDecl>(decl->getTemplatedDecl()))
		WalkUpFromCXXDeductionGuideDecl(deduction_guide);
	else if (sm.isInMainFile(decl->getLocation()) && decl->isFirstDecl())
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(Concept, {
	if (sm.isInMainFile(decl->getLocation()))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

WALKUPFROM_DECL(TypeAliasTemplate, {
	if (sm.isInMainFile(decl->getLocation()))
		decl_sink.export_using_declaration(enclosing_namespace_specifier, q_name);
})

#undef WALKUPFROM_DECL

CXXMGenASTConsumer::CXXMGenASTConsumer(
    const CompilerInstance &ci, DeclSink &decl_sink, std::string_view ns_filter, bool skip_il
) :
    visitor(decl_sink, ci.getSourceManager(), ns_filter, skip_il)
{}

ProcessHeader::ProcessHeader(DeclSink &decl_sink, std::string_view ns_filter, bool skip_il) :
    decl_sink(decl_sink),
    ns_filter(ns_filter),
    skip_il(skip_il)
{}

std::unique_ptr<ASTConsumer> ProcessHeader::CreateASTConsumer(CompilerInstance &ci, StringRef path)
{
	fs::path header_path{path.str()};
	return std::make_unique<CXXMGenASTConsumer>(ci, decl_sink, ns_filter, skip_il);
}

llvm::Error
ModuleInterfaceGenerator::save_module(std::string_view module_path, std::string_view il_header_path)
{
	auto output_decls = decl_sinks.front();
	for (const auto &decl_sink : decl_sinks | std::views::drop(1))
		output_decls.merge(decl_sink);

	// TODO: Remove redundant using-declarations from outside the export block.
	// When processing one header, we add using-declarations outside the export
	// block in the module purview to prevent declarations in the header from
	// being discarded without exporting the symbol. After merging, we might
	// find symbols that were exported as a result of processing some other
	// header, and hence their using-declarations are now redundant.

	buf += "export {\n";
	output_decls.exported_global_ns.write(buf);
	buf += "}\n";

	if (!output_decls.declarations.empty()) {
		buf += "\n";
		for (const auto &declaration : output_decls.declarations.keys()) {
			buf += declaration;
			buf += "\n";
		}
	}

	if (auto err = llvm::writeToOutput(module_path, [&](raw_ostream &os) -> llvm::Error {
		    os << buf;
		    return llvm::Error::success();
	    })) {
		return err;
	}

	if (skip_il)
		return llvm::Error::success();

	buf.clear();
	output_decls.il_global_ns.write(buf);

	if (auto err = llvm::writeToOutput(il_header_path, [&](raw_ostream &os) -> llvm::Error {
		    os << buf;
		    return llvm::Error::success();
	    })) {
		return err;
	}

	return llvm::Error::success();
}
