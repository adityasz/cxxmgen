#include "ModuleGenerator/ModuleGenerator.h"

#include <clang/AST/ASTContext.h>
#include <llvm/Support/raw_ostream.h>

#include <filesystem>
#include <ranges>

thread_local size_t cxxmgen::curr_source_idx = 0;

using namespace cxxmgen;
using namespace clang;
using namespace tooling;

template <bool Global>
bool NamespaceRecord<Global>::empty() const
{
	return namespace_name_to_record_map.empty()
	       && unqualified_ids.empty()
	       && declarations.empty()
	       && namespace_aliases.empty();
}

template <bool Global>
NamespaceRecord<Global> &NamespaceRecord<Global>::merge(const NamespaceRecord &other)
{
	declarations.insert_range(other.declarations);
	unqualified_ids.insert_range(other.unqualified_ids);
	namespace_aliases.insert_range(other.namespace_aliases);
	for (auto &[name, ns_map] : other.namespace_name_to_record_map)
		namespace_name_to_record_map[name].merge(ns_map);
	return *this;
}

template <bool Global>
NamespaceRecord<Global> &NamespaceRecord<Global>::subtract(const NamespaceRecord &other)
{
	for (auto it = declarations.begin(); it != declarations.end();) {
		if (other.declarations.contains(it->getKey()))
			declarations.erase(it++);
		else
			++it;
	}

	for (auto it = unqualified_ids.begin(); it != unqualified_ids.end();) {
		if (other.unqualified_ids.contains(it->getKey()))
			unqualified_ids.erase(it++);
		else
			++it;
	}

	for (auto it = namespace_aliases.begin(); it != namespace_aliases.end();) {
		if (other.namespace_aliases.contains(*it))
			namespace_aliases.erase(it++);
		else
			++it;
	}

	for (auto entry = namespace_name_to_record_map.begin();
	     entry != namespace_name_to_record_map.end();) {
		auto other_entry = other.namespace_name_to_record_map.find(entry->getKey());
		if (other_entry != other.namespace_name_to_record_map.end())
			entry->getValue().subtract(other_entry->getValue());

		if (entry->getValue().empty())
			namespace_name_to_record_map.erase(entry++);
		else
			++entry;
	}

	return *this;
}

DeclSink &DeclSink::merge(const DeclSink &other)
{
	exported_global_ns.merge(other.exported_global_ns);
	il_global_ns.merge(other.il_global_ns);
	global_ns.merge(other.global_ns);
	return *this;
}

DeclVisitor::DeclVisitor(
    DeclSink                                               &generator,
    const SourceManager                                    &sm,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<256>>> &restrict_paths,
    bool                                                    skip_il
) :
    decl_sink(generator),
    sm(sm),
    ns_filter(ns_filter),
    restrict_paths(restrict_paths),
    skip_il(skip_il)
{}

bool DeclVisitor::is_location_accepted(SourceLocation loc) const
{
	if (!restrict_paths.has_value())
		return true;
	if (restrict_paths->empty())
		return sm.isInMainFile(loc);
	auto filename = sm.getFilename(loc);
	if (filename.empty())
		return false;
	SmallString<256> path(filename);
	if (llvm::sys::fs::make_absolute(path))
		return false;
	llvm::sys::path::remove_dots(path, true);
	return std::ranges::any_of(*restrict_paths, [&](const auto &rp) {
		return std::ranges::mismatch(rp, path).in1 == rp.end();
	});
}

// TODO: Remove the getQualifiedNameAsString calls and manually get qualified name
template <typename F>
static decltype(auto) with_split_qualified_name(std::string q_name, F &&f)
{
	SmallVector<StringRef> parts;
	for (const auto &ns : std::views::split(q_name, std::string_view("::")))
		parts.emplace_back(StringRef{ns.data(), ns.size()});
	return std::forward<F>(f)(parts | std::views::take(parts.size() - 1), parts.back());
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

#define WALKUPFROM_DECL(TYPE, ...)                                                                \
	bool DeclVisitor::WalkUpFrom##TYPE##Decl(TYPE##Decl *decl)                                    \
	{                                                                                             \
		if (decl->isImplicit()                                                                    \
		    || !decl->getQualifiedNameAsString().contains(ns_filter)                              \
		    || !is_location_accepted(decl->getLocation())) {                                      \
			return true;                                                                          \
		}                                                                                         \
		with_split_qualified_name(                                                                \
		    decl->getQualifiedNameAsString(),                                                     \
		    [&]([[maybe_unused]] auto nested_name_specifier,                                      \
		        [[maybe_unused]] auto unqualified_id) { __VA_ARGS__; }                            \
		);                                                                                        \
		return true;                                                                              \
	}

WALKUPFROM_DECL(NamespaceAlias, {
	decl_sink.add_namespace_alias_declaration(
	    nested_name_specifier,
	    unqualified_id,
	    decl->getAliasedNamespace()->getQualifiedNameAsString()
	);
})

WALKUPFROM_DECL(TypedefName, {
	decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(Enum, {
	if (decl->isThisDeclarationADefinition()) {
		if (decl->getDeclName().isEmpty()) {
			for (auto enumerator : decl->enumerators()) {
				decl_sink.add_using_declaration(nested_name_specifier, enumerator->getName());
			}
		} else {
			decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
		}
	}
})

WALKUPFROM_DECL(CXXRecord, {
	// ignore forward declarations
	if (decl->isThisDeclarationADefinition())
		decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(ClassTemplateSpecialization, {
	decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(Function, {
	handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(CXXDeductionGuide, {
	if (auto *template_decl = decl->getDeducedTemplate()) {
		if (auto *redecl_template = dyn_cast<RedeclarableTemplateDecl>(template_decl)) {
			with_split_qualified_name(
			    redecl_template->getQualifiedNameAsString(), [&](auto ns, auto unq_id) {
				    if (!is_location_accepted(redecl_template->getLocation()))
					    decl_sink.add_using_declaration<false>(ns, unq_id);
			    }
			);
		}
	}
})

WALKUPFROM_DECL(CXXMethod, {
	auto parent = decl->getParent();
	with_split_qualified_name(parent->getQualifiedNameAsString(), [&](auto ns, auto unq_id) {
		if (!is_location_accepted(parent->getLocation()))
			decl_sink.add_using_declaration<false>(ns, unq_id);
	});
})

WALKUPFROM_DECL(Var, { handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id); })

WALKUPFROM_DECL(Template, {
	decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(FunctionTemplate, {
	auto *fd = decl->getTemplatedDecl();
	if (auto *deduction_guide = dyn_cast<CXXDeductionGuideDecl>(fd)) {
		WalkUpFromCXXDeductionGuideDecl(deduction_guide);
	} else if (fd->isCXXClassMember()) {
		auto *parent = static_cast<CXXRecordDecl *>(fd->getDeclContext());
		with_split_qualified_name(parent->getQualifiedNameAsString(), [&](auto ns, auto unq_id) {
			if (!is_location_accepted(parent->getLocation()))
				decl_sink.add_using_declaration<false>(ns, unq_id);
		});
	} else {
		handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
	}
})

WALKUPFROM_DECL(VarTemplate, {
	handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
})

#undef WALKUPFROM_DECL

CXXMGenASTConsumer::CXXMGenASTConsumer(
    const CompilerInstance                                 &ci,
    DeclSink                                               &decl_sink,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<256>>> &restrict_paths,
    bool                                                    skip_il
) :
    visitor(decl_sink, ci.getSourceManager(), ns_filter, restrict_paths, skip_il)
{}

ProcessHeader::ProcessHeader(
    DeclSink                                               &decl_sink,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<256>>> &restrict_paths,
    bool                                                    skip_il
) :
    decl_sink(decl_sink),
    ns_filter(ns_filter),
    restrict_paths(restrict_paths),
    skip_il(skip_il)
{}

std::unique_ptr<ASTConsumer> ProcessHeader::CreateASTConsumer(CompilerInstance &ci, StringRef path)
{
	std::filesystem::path header_path{path.str()};
	return std::make_unique<CXXMGenASTConsumer>(ci, decl_sink, ns_filter, restrict_paths, skip_il);
}

llvm::Error
ModuleInterfaceGenerator::save_module(std::string_view module_path, std::string_view il_header_path)
{
	auto output_decls = decl_sinks.front();
	for (const auto &decl_sink : decl_sinks | std::views::drop(1))
		output_decls.merge(decl_sink);

	buf += "\nexport {\n";
	output_decls.exported_global_ns.write(buf);
	buf += "}\n";

	output_decls.global_ns.subtract(output_decls.exported_global_ns);

	if (!output_decls.global_ns.empty()) {
		buf += "\n";
		output_decls.global_ns.write<true>(buf);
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

namespace cxxmgen {

template class NamespaceRecord<true>;
template class NamespaceRecord<false>;

} // namespace cxxmgen
