#include "ModuleGenerator/ModuleGenerator.h"

#include <clang/AST/ASTContext.h>
#include <llvm/Support/raw_ostream.h>

#include <deque>
#include <format>
#include <iterator>
#include <ranges>
#include <sstream>
#include <utility>

thread_local size_t cxxmgen::curr_source_idx = 0;

using namespace cxxmgen;
using namespace clang;
using namespace tooling;

void NamespaceScope::write(std::string &content) const
{
	for (const std::string &symbol : symbols)
		content += std::format("{};\n", symbol);
	for (const auto &[name, ns] : namespace_scope_map) {
		content += "namespace " + name + " {\n";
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
    bool                                           use_angle_brackets,
    bool                                           create_il_header
) :
    header_path(std::move(header_path)),
    module_name(std::move(module_name)),
    diags(diags),
    module_content(module_content),
    il_header_content(il_header_content),
    replace_paths(replace_paths),
    use_angle_brackets(use_angle_brackets),
    create_il_header(create_il_header)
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

void ModuleInterfaceGenerator::add_symbol(const NamedDecl *decl)
{
	if (decl == nullptr || !decl->isFirstDecl())
		return;

	auto                         qName = decl->getQualifiedNameAsString();
	std::deque<std::string_view> qNameSplit;
	for (const auto ns : std::views::split(qName, std::string_view("::"))) {
		if (std::string_view nsSv(ns.begin(), ns.end()); nsSv != "(anonymous namespace)")
			qNameSplit.emplace_back(nsSv);
	}
	const auto qNameNs = qNameSplit | std::views::take(qNameSplit.size() - 1);

	if (decl->getLinkageInternal() == Linkage::Internal) {
		if (create_il_header) {
			auto &[symbols, _] = il_ns.namespace_scope(qNameNs);
			std::string              symbol;
			llvm::raw_string_ostream rso(symbol);
			decl->print(rso);
			symbols.emplace(symbol);
		} else {
			llvm::errs() << qName + " has internal linkage. Skipping.\n";
		}
	} else {
		auto &[symbols, _] = top_level_ns.namespace_scope(qNameNs);
		std::stringstream symbol;
		std::ranges::copy(qNameNs, std::ostream_iterator<std::string_view>(symbol, "::"));
		symbol << qNameSplit.back();
		symbols.emplace("using " + symbol.str());
	}
}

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
	top_level_ns.write(module_content);
	module_content += "}\n";
	if (create_il_header)
		il_ns.write(il_header_content);
}

FindAllSymbolsVisitor::FindAllSymbolsVisitor(
    ModuleInterfaceGenerator &wrapper, std::string_view ns_filter
) :
    wrapper(wrapper),
    ns_filter(ns_filter)
{}

bool FindAllSymbolsVisitor::TraverseDecl(Decl *decl)
{
	switch (decl->getKind()) {
	case Decl::TranslationUnit:
		return TraverseTranslationUnitDecl(static_cast<TranslationUnitDecl *>(decl));
	case Decl::Namespace: return TraverseNamespaceDecl(static_cast<NamespaceDecl *>(decl));
	default:              break;
	}
	switch (decl->getKind()) {
#define ABSTRACT_DECL(DECL)
#define DECL(CLASS, BASE)                                                                         \
	case Decl::CLASS:                                                                             \
		if (!WalkUpFrom##CLASS##Decl(static_cast<CLASS##Decl *>(decl)))                           \
			return false;                                                                         \
		break;
#include "clang/AST/DeclNodes.inc"
	}
	return true;
}

#define VISIT_DECL(TYPE)                                                                          \
	bool FindAllSymbolsVisitor::Visit##TYPE##Decl(TYPE##Decl *decl)                               \
	{                                                                                             \
		if (!decl->isImplicit() && decl->getQualifiedNameAsString().contains(ns_filter))          \
			wrapper.add_symbol(decl);                                                             \
		return true;                                                                              \
	}

VISIT_DECL(Tag)
VISIT_DECL(TypedefName)
VISIT_DECL(Function)
VISIT_DECL(Var)
VISIT_DECL(Template)
#undef VISIT_DECL

CMGConsumer::CMGConsumer(
    const CompilerInstance                        &ci,
    const fs::path                                &path,
    std::string                                    module_name,
    std::string                                   &module_content,
    std::string                                   &il_header_content,
    std::string_view                               ns_filter,
    std::span<std::pair<std::string, std::string>> replace_paths,
    bool                                           use_angle_brackets,
    bool                                           create_il_header
) :
    wrapper(
        path,
        std::move(module_name),
        ci.getDiagnostics(),
        module_content,
        il_header_content,
        replace_paths,
        use_angle_brackets,
        create_il_header
    ),
    visitor(wrapper, ns_filter)
{}

void CMGConsumer::HandleTranslationUnit(ASTContext &ctx)
{ visitor.TraverseDecl(ctx.getTranslationUnitDecl()); }

CMGAction::CMGAction(
    std::string_view                               module_name,
    std::string_view                               output_dir,
    std::string                                   &module_content,
    std::string                                   &il_header_content,
    std::string_view                               ns_filter,
    std::span<std::pair<std::string, std::string>> replace_paths,
    bool                                           use_angle_brackets,
    bool                                           create_il_header
) :
    module_name(module_name),
    output_dir(output_dir),
    module_content(module_content),
    il_header_content(il_header_content),
    ns_filter(ns_filter),
    replace_paths(replace_paths),
    use_angle_brackets(use_angle_brackets),
    create_il_header(create_il_header)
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
	    create_il_header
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
	    create_il_header
	);
}
