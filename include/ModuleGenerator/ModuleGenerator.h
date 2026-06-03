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

template <typename R, typename T>
concept ForwardRangeOf = std::ranges::forward_range<R>
                         && std::constructible_from<T, std::ranges::range_reference_t<R>>;

/// This is the "union" of all scopes of a namespace.
// TODO: Store using-declarators separately
struct NamespaceScope {
	/// Declarations other than namespace-definitions.
	llvm::StringSet<>               declarations;
	/// NamespaceScope objects for each namespace defined in the scopes
	/// of this namespace.
	llvm::StringMap<NamespaceScope> namespace_scope_map;

	NamespaceScope &operator[](llvm::StringRef name) { return namespace_scope_map[name]; }

	template <ForwardRangeOf<llvm::StringRef> R>
	NamespaceScope &namespace_scope(const R &nested_name_specifier);

	template <typename... Symbols>
	    requires(std::constructible_from<llvm::StringRef, Symbols> && ...)
	void add_declarations(Symbols &&...declaration)
	{ (declarations.insert(std::forward<Symbols>(declaration)), ...); }

	NamespaceScope &merge(const NamespaceScope &other);

	/// Write the declaration-seq in this scope to `buf`.
	void write(std::string &buf) const;
};

template <ForwardRangeOf<llvm::StringRef> R>
NamespaceScope &NamespaceScope::namespace_scope(const R &nested_name_specifier)
{
	std::reference_wrapper curr = *this;
	for (auto &&ns : nested_name_specifier)
		curr = curr.get()[ns];
	return curr;
}

/// Stores
/// 1. declarations to add to the export block of the module purview to
///    export entities defined (or functions and global variables declared)
///    in a header,
/// 2. declarations to add after the export block to prevent certain
///    declarations in the header from being discarded (see decl-reachability
///    [module.global.frag]), and
/// 3. function and variable declarations with internal linkage in the header,
///    which are added to the generated header file.
struct DeclSink {
	NamespaceScope    exported_global_ns;
	llvm::StringSet<> declarations;
	NamespaceScope    il_global_ns;

	/// Adds `declaration` to the namespace described by
	/// `nested_namespace_specifier` in the declaration-seq of the
	/// export-declaration in the module purview.
	template <bool internal_linkage = false, ForwardRangeOf<llvm::StringRef> R>
	void export_declaration(const R &nested_name_specifier, llvm::StringRef declaration);

	/// Adds a using-declaration with `q_name` as the using-declarator to the
	/// namespace described by `nested_namespace_specifier` in the
	/// declaration-seq of the export-declaration in the module purview.
	template <bool internal_linkage = false, ForwardRangeOf<llvm::StringRef> R>
	void export_using_declaration(const R &nested_name_specifier, llvm::StringRef q_name);

	/// Adds a using-declaration with `q_name` as the using-declarator to the
	/// module purview.
	void add_using_declaration(llvm::StringRef q_name);

	DeclSink &merge(const DeclSink &other);
};

template <bool internal_linkage, ForwardRangeOf<llvm::StringRef> R>
void DeclSink::export_declaration(const R &nested_name_specifier, llvm::StringRef declaration)
{
	if constexpr (internal_linkage)
		il_global_ns.namespace_scope(nested_name_specifier).add_declarations(declaration);
	else
		exported_global_ns.namespace_scope(nested_name_specifier).add_declarations(declaration);
}


template <bool internal_linkage, ForwardRangeOf<llvm::StringRef> R>
void DeclSink::export_using_declaration(const R &nested_name_specifier, llvm::StringRef q_name)
{
	// NamedDecl::getQualifiedNameAsString() does not return a qualified name for
	// declarations in the global namespace
	auto potentially_unq_name = std::string_view(q_name);
	export_declaration<internal_linkage>(
	    nested_name_specifier,
	    nested_name_specifier.empty() ? std::format("using ::{};", potentially_unq_name)
	                                  : std::format("using {};", potentially_unq_name)
	);
}

class DeclVisitor : public clang::RecursiveASTVisitor<DeclVisitor> {
	DeclSink                   &decl_sink;
	const clang::SourceManager &sm;
	std::string_view            ns_filter;
	bool                        skip_il; // anonymous namespaces always skipped

public:
	DeclVisitor(
	    DeclSink                   &generator,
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
	bool is_interesting_definition(const T *decl) const
	{ return decl->isThisDeclarationADefinition() && sm.isInMainFile(decl->getLocation()); }

	void add_using_declaration_if_decl_not_in_main_file(const clang::NamedDecl *decl) const;
};

class CXXMGenASTConsumer : public clang::ASTConsumer {
	DeclVisitor visitor;

public:
	CXXMGenASTConsumer(
	    const clang::CompilerInstance &ci,
	    DeclSink                      &decl_sink,
	    std::string_view               ns_filter,
	    bool                           skip_il
	);

	void HandleTranslationUnit(clang::ASTContext &ctx) override
	{ visitor.TraverseTranslationUnitDecl(ctx.getTranslationUnitDecl()); }
};

class ProcessHeader : public clang::ASTFrontendAction {
	DeclSink        &decl_sink;
	std::string_view ns_filter;
	bool             skip_il;

public:
	ProcessHeader(DeclSink &decl_sink, std::string_view ns_filter, bool skip_il);

protected:
	std::unique_ptr<clang::ASTConsumer>
	CreateASTConsumer(clang::CompilerInstance &ci, llvm::StringRef path) override;
};

class ModuleInterfaceGenerator : public clang::tooling::FrontendActionFactory {
	std::vector<DeclSink> decl_sinks;
	std::string_view      ns_filter;
	std::string           buf;
	bool                  skip_il;

	ModuleInterfaceGenerator(std::string_view ns_filter, bool skip_il) :
	    ns_filter(ns_filter),
	    buf({}),
	    skip_il(skip_il)
	{ buf.reserve(1000); }

public:
	template <std::ranges::range R, typename T>
	    requires(
	        std::constructible_from<std::string_view, T>
	        && std::tuple_size_v<std::ranges::range_value_t<R>> == 2
	        && std::same_as<std::string_view, std::tuple_element_t<0, std::ranges::range_value_t<R>>>
	        && std::same_as<std::string_view, std::tuple_element_t<1, std::ranges::range_value_t<R>>>
	    )
	static llvm::Expected<ModuleInterfaceGenerator> make(
	    std::span<const T> source_paths,
	    const R           &replace_paths,
	    std::string_view   module_name,
	    std::string_view   ns_filter,
	    bool               use_angle_brackets,
	    bool               skip_il
	)
	{
		ModuleInterfaceGenerator gen{ns_filter, skip_il};
		gen.decl_sinks = std::vector{source_paths.size(), DeclSink{}};

		// write the global module fragment
		gen.buf              = "module;\n\n";
		std::string_view fmt = use_angle_brackets ? "#include <{}>\n" : "#include \"{}\"\n";
		std::string_view replaced_fmt = use_angle_brackets ? "#include <{}{}{}>\n"
		                                                   : "#include \"{}{}{}\"\n";
		for (const auto &source_path :
		     source_paths | std::views::transform([](auto &&p) { return std::string_view{p}; })) {
			for (const auto &[from, to] : replace_paths) {
				if (from.empty()) {
					return llvm::createStringError(
					    std::errc::invalid_argument,
					    "the string to replace with %.*s is empty",
					    static_cast<int>(to.length()),
					    to.data()
					);
				}
				if (size_t pos = source_path.find(from); pos != std::string::npos) {
					if (pos == 0 && from.size() == source_path.size() && to.empty()) {
						return llvm::createStringError(
						    std::errc::invalid_argument,
						    "header path %.*s is empty after replacement",
						    static_cast<int>(source_path.length()),
						    source_path.data()
						);
					}
					auto sub1 = source_path.substr(0, pos);
					auto sub2 = source_path.substr(pos + from.length());
					std::vformat_to(
					    std::back_inserter(gen.buf),
					    replaced_fmt,
					    std::make_format_args(sub1, to, sub2)
					);
					goto continue_outer;
				}
			}
			std::vformat_to(std::back_inserter(gen.buf), fmt, std::make_format_args(source_path));
continue_outer:
		}

		std::format_to(std::back_inserter(gen.buf), "\nexport module {};\n", module_name);
		return gen;
	}

	std::unique_ptr<clang::FrontendAction> create() override
	{ return std::make_unique<ProcessHeader>(decl_sinks[curr_source_idx], ns_filter, skip_il); }

	llvm::Error save_module(std::string_view module_path, std::string_view il_header_path);
};

}  // namespace cxxmgen
