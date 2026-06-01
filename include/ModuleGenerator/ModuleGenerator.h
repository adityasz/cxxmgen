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
    std::ranges::range<R>
    && std::constructible_from<llvm::StringRef, std::ranges::range_reference_t<R>>;

template <typename T>
concept StringRefConstructible = std::constructible_from<llvm::StringRef, T>;

struct NamespaceScope {
	llvm::StringSet<>               declarations;
	llvm::StringMap<NamespaceScope> namespace_scope_map;

	NamespaceScope &operator[](llvm::StringRef name);

	template <StringRefRange R>
	NamespaceScope &namespace_scope(const R &nested_name_specifier)
	{
		std::reference_wrapper curr = *this;
		for (auto &&ns : nested_name_specifier)
			curr = curr.get()[ns];
		return curr;
	}

	template <StringRefConstructible... Declarations>
	void add_declarations(Declarations &&...declaration)
	{ (declarations.insert(std::forward<Declarations>(declaration)), ...); }

	void write(std::string &content) const;
};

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

	template <bool internal_linkage = false, StringRefRange R, StringRefConstructible... Declarations>
	void
	export_declarations(const R &enclosing_namespace_specifier, Declarations &&...declaration);

	template <bool internal_linkage = false, StringRefRange R>
	void export_declaration(const R &enclosing_namespace_specifier, llvm::StringRef declaration);

	template <StringRefConstructible... Declarations>
	void add_declarations(Declarations &&...declaration);

	void add_declaration(llvm::StringRef declaration);

	void write() const;
};

template <bool internal_linkage, StringRefRange R, StringRefConstructible... Declarations>
void ModuleInterfaceGenerator::export_declarations(
    const R &enclosing_namespace_specifier, Declarations &&...declaration
)
{
	if constexpr (internal_linkage) {
		il_global_ns.namespace_scope(enclosing_namespace_specifier)
		    .add_declarations(std::forward<Declarations>(declaration)...);
	} else {
		exported_global_ns.namespace_scope(enclosing_namespace_specifier)
		    .add_declarations(std::forward<Declarations>(declaration)...);
	}
}

template <bool internal_linkage, StringRefRange R>
void ModuleInterfaceGenerator::export_declaration(
    const R &enclosing_namespace_specifier, llvm::StringRef declaration
)
{ export_declarations<internal_linkage>(enclosing_namespace_specifier, declaration); }

template <StringRefConstructible... Declarations>
void ModuleInterfaceGenerator::add_declarations(Declarations &&...declaration)
{ declarations.insert(std::forward<Declarations>(declaration)...); }

inline void ModuleInterfaceGenerator::add_declaration(llvm::StringRef declaration)
{ add_declarations(declaration); }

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

	template <StringRefRange R>
	void
	export_using_name_declaration(const R &enclosing_namespace_specifier, std::string_view q_name);

	template <typename T>
	    requires(
	        std::same_as<T, clang::FunctionDecl>
	        || std::same_as<T, clang::TagDecl>
	        || std::same_as<T, clang::ClassTemplateDecl>
	    )
	bool is_interesting_definition(const T *decl) const;

	void handle_specialization(const clang::NamedDecl *specialized_template) const;

	template <typename T>
	    requires(
	        std::same_as<T, clang::ClassTemplateSpecializationDecl>
	        || std::same_as<T, clang::ClassTemplatePartialSpecializationDecl>
	        || std::same_as<T, clang::VarTemplateSpecializationDecl>
	        || std::same_as<T, clang::VarTemplatePartialSpecializationDecl>
	    )
	void handle_class_or_var_specialization(const T *decl);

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
};

template <StringRefRange R>
void FindAllSymbolsVisitor::export_using_name_declaration(
    const R &enclosing_namespace_specifier, std::string_view q_name
)
{
	if (enclosing_namespace_specifier.empty()) {
		generator.export_declaration(
		    enclosing_namespace_specifier, std::format("using ::{};", q_name)
		);
	} else {
		generator.export_declaration(
		    enclosing_namespace_specifier, std::format("using {};", q_name)
		);
	}
}

template <typename T>
    requires(
        std::same_as<T, clang::FunctionDecl>
        || std::same_as<T, clang::TagDecl>
        || std::same_as<T, clang::ClassTemplateDecl>
    )
bool FindAllSymbolsVisitor::is_interesting_definition(const T *decl) const
{ return decl->isThisDeclarationADefinition() && sm.isInMainFile(decl->getLocation()); }

template <typename T>
    requires(
        std::same_as<T, clang::ClassTemplateSpecializationDecl>
        || std::same_as<T, clang::ClassTemplatePartialSpecializationDecl>
        || std::same_as<T, clang::VarTemplateSpecializationDecl>
        || std::same_as<T, clang::VarTemplatePartialSpecializationDecl>
    )
void FindAllSymbolsVisitor::handle_class_or_var_specialization(const T *decl)
{
	auto specialized_template =
	    decl->getSpecializedTemplate()->getTemplatedDecl()->getDefinition();
	handle_specialization(specialized_template);
}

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
