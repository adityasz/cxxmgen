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
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cxxmgen {

namespace fs = std::filesystem;

extern thread_local size_t curr_source_idx;

extern llvm::cl::opt<std::string> output;

namespace detail {
struct StringHash {
	using is_transparent = void;
	[[nodiscard]] size_t operator()(const char *txt) const
	{ return std::hash<std::string_view>{}(txt); }
	[[nodiscard]] size_t operator()(std::string_view txt) const
	{ return std::hash<std::string_view>{}(txt); }
};
} // namespace detail

struct NamespaceScope {
	std::unordered_set<std::string> symbols;
	std::unordered_map<std::string, NamespaceScope, detail::StringHash, std::equal_to<>>
		namespace_scope_map;

	NamespaceScope &operator[](std::string_view name)
	{
		if (auto it = namespace_scope_map.find(name); it != namespace_scope_map.end())
			return it->second;
		auto [new_it, _] = namespace_scope_map.emplace(name, NamespaceScope{});
		return new_it->second;
	}

	template <std::ranges::range R>
		requires std::constructible_from<std::string, std::ranges::range_reference_t<R>>
	NamespaceScope &namespace_scope(const R &path)
	{
		std::reference_wrapper curr = *this;
		for (auto &&ns : path)
			curr = curr.get()[ns];
		return curr;
	}

	void write(std::string &content) const;
};

class ModuleInterfaceGenerator {
	std::string                                    header_path;
	std::string                                    module_name;
	clang::DiagnosticsEngine                      &diags;
	std::string                                   &module_content;
	std::string                                   &il_header_content;
	std::span<std::pair<std::string, std::string>> replace_paths;
	NamespaceScope                                 top_level_ns;
	NamespaceScope                                 il_ns;
	bool                                           use_angle_brackets;
	bool                                           create_il_header;

public:
	ModuleInterfaceGenerator(
	    std::string                                    header_path,
	    std::string                                    module_name,
	    clang::DiagnosticsEngine                      &diags,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::span<std::pair<std::string, std::string>> replace_paths      = {},
	    bool                                           use_angle_brackets = false,
	    bool                                           create_il_header   = false
	);

	~ModuleInterfaceGenerator();

	void add_symbol(const clang::NamedDecl *decl);

	void write() const;
};

class FindAllSymbolsVisitor : public clang::RecursiveASTVisitor<FindAllSymbolsVisitor> {
	ModuleInterfaceGenerator &wrapper;
	std::string_view          ns_filter;

public:
	FindAllSymbolsVisitor(ModuleInterfaceGenerator &wrapper, std::string_view ns_filter);

	bool TraverseDecl(clang::Decl *decl);

#define VISIT_DECL(TYPE) bool Visit##TYPE##Decl(clang::TYPE##Decl *decl);

	VISIT_DECL(Tag)
	VISIT_DECL(TypedefName)
	VISIT_DECL(Function)
	VISIT_DECL(Var)
	VISIT_DECL(Template)
#undef VISIT_DECL
};

class CMGConsumer : public clang::ASTConsumer {
	ModuleInterfaceGenerator wrapper;
	FindAllSymbolsVisitor    visitor;

public:
	CMGConsumer(
	    const clang::CompilerInstance                 &ci,
	    const fs::path                                &path,
	    std::string                                    module_name,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::string_view                               ns_filter,
	    std::span<std::pair<std::string, std::string>> replace_paths      = {},
	    bool                                           use_angle_brackets = false,
	    bool                                           create_il_header   = false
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
	bool                                           create_il_header;

public:
	CMGAction(
	    std::string_view                               module_name,
	    std::string_view                               output_dir,
	    std::string                                   &module_content,
	    std::string                                   &il_header_content,
	    std::string_view                               ns_filter,
	    std::span<std::pair<std::string, std::string>> replace_paths      = {},
	    bool                                           use_angle_brackets = false,
	    bool                                           create_il_header   = false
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
