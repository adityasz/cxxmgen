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
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

template <int N>
struct llvm::DenseMapInfo<llvm::SmallString<N>> {
	static SmallString<N> getEmptyKey() { return SmallString<N>{"\xFE"}; }

	static SmallString<N> getTombstoneKey() { return SmallString<N>{"\xFF"}; }

	static unsigned getHashValue(const SmallString<N> &Val)
	{ return DenseMapInfo<StringRef>::getHashValue(Val); }

	static bool isEqual(const SmallString<N> &LHS, const SmallString<N> &RHS)
	{ return LHS == RHS; }
};

namespace cxxmgen {

extern thread_local size_t curr_source_idx;

template <typename R, typename T>
concept Range =
    std::ranges::forward_range<R>
    && std::constructible_from<T, std::ranges::range_reference_t<R>>
    && std::
        derived_from<std::remove_cvref_t<R>, std::ranges::view_interface<std::remove_cvref_t<R>>>;

template <bool Global = false>
class NamespaceRecord {
	llvm::StringMap<NamespaceRecord<>> namespace_name_to_record_map;
	llvm::StringSet<>                  unqualified_ids;
	llvm::StringSet<>                  declarations;
	llvm::DenseSet<std::pair<llvm::SmallString<16>, llvm::SmallString<16>>> namespace_aliases;

public:
	[[nodiscard]] bool empty() const;

	NamespaceRecord<> &operator[](llvm::StringRef name)
	{ return namespace_name_to_record_map[name]; }

	template <Range<llvm::StringRef> R>
	NamespaceRecord<> &namespace_record(const R &nested_name_specifier);

	void add_declaration(llvm::StringRef declaration) { declarations.insert(declaration); }

	void add_unqualified_id(llvm::StringRef id) { unqualified_ids.insert(id); }

	void add_namespace_alias(llvm::StringRef alias, llvm::StringRef target)
	{ namespace_aliases.insert({alias, target}); }

	NamespaceRecord &merge(const NamespaceRecord &other);

	NamespaceRecord &subtract(const NamespaceRecord &other);

	template <bool flatten = false>
	void write(std::string &buf) const
	{ write_impl<flatten>(buf, ""); }

private:
	template <bool flatten>
	void write_impl(std::string &buf, const llvm::Twine &nested_name_specifier) const;

	template <bool>
	friend class NamespaceRecord;
};

extern template class NamespaceRecord<true>;
extern template class NamespaceRecord<false>;

template <bool Global>
template <Range<llvm::StringRef> R>
NamespaceRecord<> &NamespaceRecord<Global>::namespace_record(const R &nested_name_specifier)
{
	assert(!nested_name_specifier.empty());
	std::reference_wrapper record = namespace_name_to_record_map[nested_name_specifier.front()];
	for (auto &&ns : nested_name_specifier | std::views::drop(1))
		record = record.get()[ns];
	return record;
}

template <bool Global>
template <bool flatten>
void NamespaceRecord<Global>::write_impl(
    std::string &buf, const llvm::Twine &nested_name_specifier
) const
{
	for (const auto &using_declarator : unqualified_ids.keys()) {
		buf += "using ";
		if constexpr (Global)
			buf += "::";
		else
			llvm::raw_string_ostream(buf) << nested_name_specifier;
		buf += using_declarator;
		buf += ";\n";
	}

	for (const auto &declaration : declarations.keys()) {
		buf += declaration;
		buf += "\n";
	}

	for (const auto &[alias, target] : namespace_aliases) {
		std::format_to(
		    std::back_inserter(buf),
		    "namespace {} = {};\n",
		    std::string_view{alias},
		    std::string_view{target}
		);
	}

	for (const auto &[name, ns] : namespace_name_to_record_map) {
		if constexpr (!flatten)
			std::format_to(std::back_inserter(buf), "namespace {} {{\n", std::string_view{name});
		ns.write_impl<flatten>(buf, nested_name_specifier + name + "::");
		if constexpr (!flatten)
			buf += "}\n";
	}
}

struct DeclSink {
	NamespaceRecord<true> exported_global_ns;
	NamespaceRecord<true> global_ns;
	NamespaceRecord<true> il_global_ns;

	template <bool internal_linkage = false, bool exported = true, Range<llvm::StringRef> R>
	void add_declaration(const R &nested_name_specifier, llvm::StringRef declaration);

	template <bool exported = true, Range<llvm::StringRef> R>
	void add_using_declaration(const R &nested_name_specifier, llvm::StringRef q_name);

	template <Range<llvm::StringRef> R>
	void add_namespace_alias_declaration(
	    const R &nested_name_specifier, llvm::StringRef alias, llvm::StringRef target
	);

	DeclSink &merge(const DeclSink &other);

private:
	template <bool internal_linkage, bool exported, Range<llvm::StringRef> R, typename F>
	void with_namespace_record(const R &nested_name_specifier, F &&f);
};

template <bool internal_linkage, bool exported, Range<llvm::StringRef> R, typename F>
void DeclSink::with_namespace_record(const R &nested_name_specifier, F &&f)
{
	static_assert(!internal_linkage || (internal_linkage && exported));
	NamespaceRecord<true> &global = [&]() -> NamespaceRecord<true> & {
		if constexpr (internal_linkage)
			return il_global_ns;
		else if constexpr (exported)
			return exported_global_ns;
		else
			return global_ns;
	}();
	if (nested_name_specifier.empty())
		std::forward<F>(f)(global);
	else
		std::forward<F>(f)(global.namespace_record(nested_name_specifier));
}

template <bool internal_linkage, bool exported, Range<llvm::StringRef> R>
void DeclSink::add_declaration(const R &nested_name_specifier, llvm::StringRef declaration)
{
	with_namespace_record<internal_linkage, exported>(nested_name_specifier, [&](auto &record) {
		record.add_declaration(declaration);
	});
}

template <bool exported, Range<llvm::StringRef> R>
void DeclSink::add_using_declaration(const R &nested_name_specifier, llvm::StringRef q_name)
{
	with_namespace_record<false, exported>(nested_name_specifier, [&](auto &record) {
		record.add_unqualified_id(q_name);
	});
}

template <Range<llvm::StringRef> R>
void DeclSink::add_namespace_alias_declaration(
    const R &nested_name_specifier, llvm::StringRef alias, llvm::StringRef target
)
{
	with_namespace_record<false, true>(nested_name_specifier, [&](auto &record) {
		record.add_namespace_alias(alias, target);
	});
}

class DeclVisitor : public clang::RecursiveASTVisitor<DeclVisitor> {
	DeclSink                                              &decl_sink;
	const clang::SourceManager                            &sm;
	std::string_view                                       ns_filter;
	std::optional<std::span<const llvm::SmallString<256>>> restrict_paths;
	bool skip_il; // anonymous namespaces always skipped

public:
	DeclVisitor(
	    DeclSink                                                     &generator,
	    const clang::SourceManager                                   &sm,
	    std::string_view                                              ns_filter,
	    const std::optional<std::span<const llvm::SmallString<256>>> &restrict_paths,
	    bool                                                          skip_il
	);

	[[nodiscard]] bool is_location_accepted(clang::SourceLocation loc) const;

	bool TraverseDecl(clang::Decl *decl);

#define WALKUPFROM_DECL(TYPE) bool WalkUpFrom##TYPE##Decl(clang::TYPE##Decl *decl);
	WALKUPFROM_DECL(NamespaceAlias)
	WALKUPFROM_DECL(TypedefName)
	WALKUPFROM_DECL(Enum)
	WALKUPFROM_DECL(CXXRecord)
	WALKUPFROM_DECL(ClassTemplateSpecialization)
	WALKUPFROM_DECL(Function)
	WALKUPFROM_DECL(CXXDeductionGuide)
	WALKUPFROM_DECL(CXXMethod)
	WALKUPFROM_DECL(Var)
	WALKUPFROM_DECL(Template)
	WALKUPFROM_DECL(FunctionTemplate)
	WALKUPFROM_DECL(VarTemplate)
#undef WALKUPFROM_DECL

private:
	template <Range<llvm::StringRef> R>
	void handle_possibly_il_decl(
	    const clang::NamedDecl *decl,
	    const R                &nested_name_specifier,
	    llvm::StringRef         unqualified_id
	);
};

template <Range<llvm::StringRef> R>
void DeclVisitor::handle_possibly_il_decl(
    const clang::NamedDecl *decl, const R &nested_name_specifier, llvm::StringRef unqualified_id
)
{
	if (decl->getLinkageInternal() == clang::Linkage::Internal) {
		if (!skip_il) {
			llvm::SmallString<256>    declaration;
			llvm::raw_svector_ostream rso(declaration);
			decl->print(rso);
			decl_sink.add_declaration<true>(nested_name_specifier, declaration);
		}
	} else {
		decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
	}
}

class CXXMGenASTConsumer : public clang::ASTConsumer {
	DeclVisitor visitor;

public:
	CXXMGenASTConsumer(
	    const clang::CompilerInstance                                &ci,
	    DeclSink                                                     &decl_sink,
	    std::string_view                                              ns_filter,
	    const std::optional<std::span<const llvm::SmallString<256>>> &restrict_paths,
	    bool                                                          skip_il
	);

	void HandleTranslationUnit(clang::ASTContext &ctx) override
	{ visitor.TraverseTranslationUnitDecl(ctx.getTranslationUnitDecl()); }
};

class ProcessHeader : public clang::ASTFrontendAction {
	DeclSink                                                     &decl_sink;
	std::string_view                                              ns_filter;
	const std::optional<std::span<const llvm::SmallString<256>>> &restrict_paths;
	bool                                                          skip_il;

public:
	ProcessHeader(
	    DeclSink                                                     &decl_sink,
	    std::string_view                                              ns_filter,
	    const std::optional<std::span<const llvm::SmallString<256>>> &restrict_paths,
	    bool                                                          skip_il
	);

protected:
	std::unique_ptr<clang::ASTConsumer>
	CreateASTConsumer(clang::CompilerInstance &ci, llvm::StringRef path) override;
};

class ModuleInterfaceGenerator : public clang::tooling::FrontendActionFactory {
	std::vector<DeclSink>                                  decl_sinks;
	std::string_view                                       ns_filter;
	std::optional<std::span<const llvm::SmallString<256>>> restrict_paths;
	std::string                                            buf;
	bool                                                   skip_il;

	ModuleInterfaceGenerator(
	    std::string_view                                              ns_filter,
	    const std::optional<std::span<const llvm::SmallString<256>>> &restrict_paths,
	    bool                                                          skip_il
	) :
	    ns_filter(ns_filter),
	    restrict_paths(restrict_paths),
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
	    std::span<const T>                                     source_paths,
	    const R                                               &replace_paths,
	    std::string_view                                       module_name,
	    std::string_view                                       ns_filter,
	    bool                                                   use_angle_brackets,
	    bool                                                   skip_il,
	    std::optional<std::span<const llvm::SmallString<256>>> restrict_paths
	)
	{
		ModuleInterfaceGenerator gen{ns_filter, restrict_paths, skip_il};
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
	{
		return std::make_unique<ProcessHeader>(
		    decl_sinks[curr_source_idx], ns_filter, restrict_paths, skip_il
		);
	}

	llvm::Error save_module(std::string_view module_path, std::string_view il_header_path);
};

}  // namespace cxxmgen
