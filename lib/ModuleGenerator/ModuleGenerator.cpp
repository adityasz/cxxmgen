module;

#include <cassert>
#ifdef BOOTSTRAP
#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/raw_ostream.h>
#endif

module ModuleGenerator;

import std;

#ifndef BOOTSTRAP
import clang.AST;
import clang.Tooling;
import llvm.ADT;
import llvm.Support;
#endif

thread_local size_t cxxmgen::curr_source_idx = 0;

using namespace cxxmgen;
using namespace clang;
using namespace tooling;

using llvm::cast, llvm::dyn_cast, llvm::isa;

/// If the qualified name is NS1::...::NSn::C1::...::Cn, where NSi are
/// namespaces and Ci are classes, this function returns {NS1, ..., NSn}
/// and C1; exporting C1 is sufficient. In case of any NSi being anonymous,
/// returns `std::nullopt`.
///
/// `decl` must have global/namespace lexical scope.
//
// Adapted from clang::NamedDecl::printNestedNameSpecifier()
static std::optional<std::pair<SmallVector<StringRef, 3>, std::string>>
split_qualified_name(const NamedDecl *decl)
{
	assert(!isa<NamespaceDecl>(decl));

	SmallVector<const DeclContext *, 8> contexts;

	auto name_in_scope = decl->getDeclName();
	for (const auto *ctx = decl->getDeclContext(); ctx; ctx = ctx->getParent()) {
		if (ctx->isInlineNamespace()
		    && name_in_scope
		    && cast<NamespaceDecl>(ctx)->isRedundantInlineQualifierFor(name_in_scope)) {
			continue;
		}

		if (ctx->isTransparentContext())
			continue;

		if (const auto *ns = dyn_cast<NamespaceDecl>(ctx); ns && ns->isAnonymousNamespace())
			return {};

		if (const auto *nd = dyn_cast<NamedDecl>(ctx)) {
			contexts.push_back(ctx);
			name_in_scope = nd->getDeclName();
		}
	}

	auto last_non_ns = std::ranges::find_last_if_not(contexts, [](const auto *ctx) {
		return dyn_cast<NamespaceDecl>(ctx);
	});
	if (last_non_ns.empty()) {
		return {std::make_pair(
		    contexts | std::views::reverse | std::views::transform([](const auto *ctx) {
			    return cast<NamedDecl>(ctx)->getName();
		    }) | std::ranges::to<SmallVector<StringRef, 3>>(),
		    decl->getNameAsString()
		)};
	}
	return {std::make_pair(
	    last_non_ns
	        | std::views::drop(1)
	        | std::views::reverse
	        | std::views::transform([](const auto *ctx) { return cast<NamedDecl>(ctx)->getName(); })
	        | std::ranges::to<SmallVector<StringRef, 3>>(),
	    cast<NamedDecl>(last_non_ns.front())->getNameAsString()
	)};
}

template <bool Global>
bool NamespaceRecord<Global>::empty() const
{
	return namespace_name_to_record_map.empty()
	       && unqualified_ids.empty()
	       && declarations.empty()
	       && namespace_aliases.empty();
}

template <bool Global>
NamespaceRecord<> &
NamespaceRecord<Global>::namespace_record(SmallVectorImpl<StringRef> &nested_name_specifier)
{
	assert(!nested_name_specifier.empty());
	std::reference_wrapper record = namespace_name_to_record_map[nested_name_specifier.front()];
	for (auto &&ns : nested_name_specifier | std::views::drop(1))
		record = record.get()[ns];
	return record;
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

void DeclSink::add_namespace_alias_declaration(
    SmallVectorImpl<StringRef> &nested_name_specifier, StringRef alias, StringRef target
)
{
	with_namespace_record<false, true>(nested_name_specifier, [&](auto &record) {
		record.add_namespace_alias(alias, target);
	});
}

DeclVisitor::DeclVisitor(
    DeclSink                                               &generator,
    const SourceManager                                    &sm,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<128>>> &restrict_paths,
    bool                                                    skip_il
) :
    decl_sink(generator),
    sm(sm),
    ns_filter({}),
    restrict_paths(restrict_paths),
    skip_il(skip_il)
{
	this->ns_filter = ns_filter
	                  | std::views::split(std::string_view{"::"})
	                  | std::views::transform([](auto sv) -> StringRef {
		                    return StringRef{sv.data(), sv.size()};
	                    })
	                  | std::ranges::to<SmallVector<StringRef, 8>>();
}

bool DeclVisitor::is_location_accepted(SourceLocation loc) const
{
	if (!restrict_paths.has_value())
		return true;
	if (restrict_paths->empty())
		return sm.isInMainFile(loc);
	auto filename = sm.getFilename(loc);
	if (filename.empty())
		return false;
	SmallString<128> path(filename);
	if (llvm::sys::fs::make_absolute(path))
		return false;
	llvm::sys::path::remove_dots(path, true);
	return std::ranges::any_of(*restrict_paths, [&](const auto &rp) {
		return std::ranges::mismatch(rp, path).in1 == rp.end();
	});
}

void DeclVisitor::handle_possibly_il_decl(
    const NamedDecl            *decl,
    SmallVectorImpl<StringRef> &nested_name_specifier,
    StringRef                   unqualified_id
) const
{
	if (decl->getLinkageInternal() == Linkage::Internal) {
		if (!skip_il) {
			SmallString<256>          declaration;
			llvm::raw_svector_ostream rso(declaration);
			decl->print(rso);
			rso << ';'; // redundant after static function definitions; don't care
			decl_sink.add_declaration<true>(nested_name_specifier, declaration);
		}
	} else {
		decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
	}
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
		if (decl->isImplicit() || !is_location_accepted(decl->getLocation()))                     \
			return true;                                                                          \
		if (auto decl_q_name = split_qualified_name(decl)) {                                      \
			auto [nested_name_specifier, unqualified_id] = *decl_q_name;                          \
			if (std::ranges::mismatch(ns_filter, nested_name_specifier).in1 == ns_filter.end()) { \
				__VA_ARGS__;                                                                      \
			}                                                                                     \
		}                                                                                         \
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
		if (unqualified_id.empty()) {
			for (auto enumerator : decl->enumerators())
				decl_sink.add_using_declaration(nested_name_specifier, enumerator->getName());
		} else {
			decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
		}
	}
})

WALKUPFROM_DECL(CXXRecord, {
	// ignore forward declarations and typedef struct
	if (decl->isThisDeclarationADefinition() && !unqualified_id.empty())
		decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(ClassTemplateSpecialization, {
	decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(Function, {
	handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(CXXDeductionGuide, {
	auto *template_decl = decl->getDeducedTemplate();
	if (auto *redecl_template = dyn_cast<RedeclarableTemplateDecl>(template_decl)) {
		auto [ns, unq_id] = *split_qualified_name(redecl_template);
		if (!is_location_accepted(redecl_template->getLocation()))
			decl_sink.add_using_declaration<false>(ns, unq_id);
	}
})

WALKUPFROM_DECL(CXXMethod, {
	auto parent       = decl->getParent();
	auto [ns, unq_id] = *split_qualified_name(parent);
	if (!is_location_accepted(parent->getLocation()))
		decl_sink.add_using_declaration<false>(ns, unq_id);
})

WALKUPFROM_DECL(Var, {
	if (decl->isStaticDataMember()) {
		auto *parent      = static_cast<CXXRecordDecl *>(decl->getDeclContext());
		auto [ns, unq_id] = *split_qualified_name(parent);
		if (!is_location_accepted(parent->getLocation()))
			decl_sink.add_using_declaration<false>(ns, unq_id);
	} else {
		handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
	}
})

WALKUPFROM_DECL(Template, {
	decl_sink.add_using_declaration(nested_name_specifier, unqualified_id);
})

WALKUPFROM_DECL(FunctionTemplate, {
	auto *fd = decl->getTemplatedDecl();
	if (auto *deduction_guide = dyn_cast<CXXDeductionGuideDecl>(fd)) {
		WalkUpFromCXXDeductionGuideDecl(deduction_guide);
	} else if (fd->isCXXClassMember()) {
		auto *parent      = static_cast<CXXRecordDecl *>(fd->getDeclContext());
		auto [ns, unq_id] = *split_qualified_name(parent);
		if (!is_location_accepted(parent->getLocation()))
			decl_sink.add_using_declaration<false>(ns, unq_id);
	} else {
		handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
	}
})

WALKUPFROM_DECL(VarTemplate, {
	auto *vd = decl->getTemplatedDecl();
	if (vd->isStaticDataMember()) {
		auto *parent      = static_cast<CXXRecordDecl *>(vd->getDeclContext());
		auto [ns, unq_id] = *split_qualified_name(parent);
		if (!is_location_accepted(parent->getLocation()))
			decl_sink.add_using_declaration<false>(ns, unq_id);
	} else {
		handle_possibly_il_decl(decl, nested_name_specifier, unqualified_id);
	}
})

#undef WALKUPFROM_DECL

CXXMGenASTConsumer::CXXMGenASTConsumer(
    const CompilerInstance                                 &ci,
    DeclSink                                               &decl_sink,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<128>>> &restrict_paths,
    bool                                                    skip_il
) :
    visitor(decl_sink, ci.getSourceManager(), ns_filter, restrict_paths, skip_il)
{}

ProcessHeader::ProcessHeader(
    DeclSink                                               &decl_sink,
    std::string_view                                        ns_filter,
    const std::optional<std::span<const SmallString<128>>> &restrict_paths,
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

	auto make_parent_dirs = [](std::string_view path) -> llvm::Error {
		llvm::SmallString<256> dir(path);
		llvm::sys::path::remove_filename(dir);
		if (dir.empty())
			return llvm::Error::success();
		if (std::error_code ec = llvm::sys::fs::create_directories(dir))
			return llvm::errorCodeToError(ec);
		return llvm::Error::success();
	};

	if (auto err = make_parent_dirs(module_path))
		return err;

	if (auto err = llvm::writeToOutput(module_path, [&](llvm::raw_ostream &os) -> llvm::Error {
		    os << buf;
		    return llvm::Error::success();
	    })) {
		return err;
	}

	if (skip_il)
		return llvm::Error::success();

	buf.clear();
	output_decls.il_global_ns.write(buf);

	if (auto err = make_parent_dirs(il_header_path))
		return err;

	if (auto err = llvm::writeToOutput(il_header_path, [&](llvm::raw_ostream &os) -> llvm::Error {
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
