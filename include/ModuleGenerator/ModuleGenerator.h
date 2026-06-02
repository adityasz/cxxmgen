#pragma once

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/StringRef.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cxxmgen {

namespace fs = std::filesystem;

extern thread_local size_t curr_source_idx;

extern llvm::cl::opt<std::string> output;

template <typename R>
concept StringRefRange =
    std::ranges::forward_range<R>
    && std::constructible_from<llvm::StringRef, std::ranges::range_reference_t<R>>;

template <typename T>
concept StringRefConstructible = std::constructible_from<llvm::StringRef, T>;

struct NamespaceScope {
	llvm::StringSet<>               declarations;
	llvm::StringMap<NamespaceScope> namespace_scope_map;

	NamespaceScope &operator[](llvm::StringRef name);

	template <StringRefRange R>
	NamespaceScope &namespace_scope(const R &nested_name_specifier);

	template <StringRefConstructible... Declarations>
	void add_declarations(Declarations &&...declaration);

	void write(std::string &content) const;
};

template <StringRefRange R>
NamespaceScope &NamespaceScope::namespace_scope(const R &nested_name_specifier)
{
	std::reference_wrapper curr = *this;
	for (auto &&ns : nested_name_specifier)
		curr = curr.get()[ns];
	return curr;
}

template <StringRefConstructible... Symbols>
void NamespaceScope::add_declarations(Symbols &&...declaration)
{ (declarations.insert(std::forward<Symbols>(declaration)), ...); }

class ModuleInterfaceGenerator {
	std::string                                    header_path;
	std::string                                    module_name;
	clang::DiagnosticsEngine                      &diags;
	std::string                                   &module_content;
	std::string                                   &il_header_content;
	std::span<std::pair<std::string, std::string>> replace_paths;
	NamespaceScope                                 exported_global_ns;
	NamespaceScope                                 il_global_ns;
	llvm::StringSet<>                              declarations;
	bool                                           use_angle_brackets;

public:
	ModuleInterfaceGenerator(
	    std::string                                    header_path,
	    std::string                                    module_name,
	    clang::DiagnosticsEngine                      &diags,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::span<std::pair<std::string, std::string>> replace_paths,
	    bool                                           use_angle_brackets
	);

	~ModuleInterfaceGenerator();

	template <bool internal_linkage = false, StringRefRange R>
	void export_declaration(const R &enclosing_namespace_specifier, llvm::StringRef declaration);

	template <bool internal_linkage = false, StringRefRange R>
	void export_using_declaration(const R &enclosing_namespace_specifier, llvm::StringRef q_name);

	void add_using_declaration(llvm::StringRef q_name);

	void write() const;
};

template <bool internal_linkage, StringRefRange R>
void ModuleInterfaceGenerator::export_declaration(
	const R &enclosing_namespace_specifier, llvm::StringRef declaration
)
{
	if constexpr (internal_linkage)
		il_global_ns.namespace_scope(enclosing_namespace_specifier).add_declarations(declaration);
	else
		exported_global_ns.namespace_scope(enclosing_namespace_specifier).add_declarations(declaration);
}


template <bool internal_linkage, StringRefRange R>
void ModuleInterfaceGenerator::export_using_declaration(
    const R &enclosing_namespace_specifier, llvm::StringRef q_name
)
{
	// NamedDecl::getQualifiedNameAsString() does not return a qualified name for
	// declarations in the global namespace
	auto potentially_unq_name = std::string_view(q_name);
	export_declaration<internal_linkage>(
	    enclosing_namespace_specifier,
	    enclosing_namespace_specifier.empty() ? std::format("using ::{};", potentially_unq_name)
	                                          : std::format("using {};", potentially_unq_name)
	);
}

inline void ModuleInterfaceGenerator::add_using_declaration(llvm::StringRef q_name)
{
	// NamedDecl::getQualifiedNameAsString() does not return a qualified name for
	// declarations in the global namespace
	auto potentially_unq_name = std::string_view(q_name);
	declarations.insert(
	    q_name.contains("::") ? std::format("using {};", potentially_unq_name)
	                          : std::format("using ::{};", potentially_unq_name)
	);
}

class FindAllSymbolsVisitor : public clang::RecursiveASTVisitor<FindAllSymbolsVisitor> {
	ModuleInterfaceGenerator   &generator;
	const clang::SourceManager &sm;
	std::string_view            ns_filter;
	bool                        skip_il; // anonymous namespaces always skipped

public:
	FindAllSymbolsVisitor(
	    ModuleInterfaceGenerator   &generator,
	    const clang::SourceManager &sm,
	    std::string_view            ns_filter,
	    bool                        skip_il
	);

	bool TraverseDecl(clang::Decl *decl);

#define WALKUPFROM_DECL(TYPE) bool WalkUpFrom##TYPE##Decl(clang::TYPE##Decl *decl);
	WALKUPFROM_DECL(NamespaceAlias)
	WALKUPFROM_DECL(TypedefName)
	WALKUPFROM_DECL(Var)
	WALKUPFROM_DECL(VarTemplate)
	WALKUPFROM_DECL(VarTemplateSpecialization)
	WALKUPFROM_DECL(Enum)
	WALKUPFROM_DECL(CXXRecord)
	WALKUPFROM_DECL(CXXMethod)
	WALKUPFROM_DECL(ClassTemplate)
	WALKUPFROM_DECL(ClassTemplateSpecialization)
	WALKUPFROM_DECL(CXXDeductionGuide)
	WALKUPFROM_DECL(Function)
	WALKUPFROM_DECL(FunctionTemplate)
	WALKUPFROM_DECL(Concept)
	WALKUPFROM_DECL(TypeAliasTemplate)
#undef WALKUPFROM_DECL

private:
	template <typename T>
		requires(
			std::same_as<T, clang::FunctionDecl>
			|| std::same_as<T, clang::TagDecl>
			|| std::same_as<T, clang::ClassTemplateDecl>
		)
	bool is_interesting_definition(const T *decl) const;

	void add_using_declaration_if_decl_not_in_main_file(const clang::NamedDecl *decl) const;
};

template <typename T>
    requires(
        std::same_as<T, clang::FunctionDecl>
        || std::same_as<T, clang::TagDecl>
        || std::same_as<T, clang::ClassTemplateDecl>
    )
bool FindAllSymbolsVisitor::is_interesting_definition(const T *decl) const
{ return decl->isThisDeclarationADefinition() && sm.isInMainFile(decl->getLocation()); }

class CMGConsumer : public clang::ASTConsumer {
	ModuleInterfaceGenerator generator;
	FindAllSymbolsVisitor    visitor;

public:
	CMGConsumer(
	    const clang::CompilerInstance                 &ci,
	    const fs::path                                &path,
	    std::string                                    module_name,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::string_view                               ns_filter,
	    std::span<std::pair<std::string, std::string>> replace_paths,
	    bool                                           use_angle_brackets,
	    bool                                           skip_il
	);

	void HandleTranslationUnit(clang::ASTContext &ctx) override;
};

class CMGAction : public clang::ASTFrontendAction {
	std::string_view                               module_name;
	fs::path                                       output_dir;
	std::string                                   &module_content;
	std::string                                   &il_header_content;
	std::string_view                               ns_filter;
	std::span<std::pair<std::string, std::string>> replace_paths;
	bool                                           use_angle_brackets;
	bool                                           skip_il;

public:
	CMGAction(
	    std::string_view                               module_name,
	    std::string_view                               output_dir,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::string_view                               ns_filter,
	    std::span<std::pair<std::string, std::string>> replace_paths,
	    bool                                           use_angle_brackets,
	    bool                                           skip_il
	);

protected:
	std::unique_ptr<clang::ASTConsumer>
	CreateASTConsumer(clang::CompilerInstance &ci, llvm::StringRef path) override;
};

class CMGActionFactory : public clang::tooling::FrontendActionFactory {
	std::string                                      module_name;
	std::string                                      ns_filter;
	std::vector<std::pair<std::string, std::string>> replace_paths;
	bool                                             use_angle_brackets;
	bool                                             create_il_header;

public:
	std::vector<std::string> module_contents;
	std::vector<std::string> il_header_contents;

	CMGActionFactory(
	    std::string                                      module_name,
	    std::string                                      ns_filter,
	    size_t                                           num_sources,
	    std::vector<std::pair<std::string, std::string>> replace_paths      = {},
	    bool                                             use_angle_brackets = false,
	    bool                                             create_il_header   = false
	);
	~CMGActionFactory() override;
	std::unique_ptr<clang::FrontendAction> create() override;
};

}  // namespace cxxmgen
