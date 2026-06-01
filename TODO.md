- [x] def TranslationUnit : DeclNode<Decl>, DeclContext;
- def Named : DeclNode<Decl, "named declarations", 1>;
  - def NamespaceBase : DeclNode<Named, "namespace declarations", 1>;
    - [x] def Namespace : DeclNode<NamespaceBase, "namespaces">, DeclContext;
    - [x] def NamespaceAlias : DeclNode<NamespaceBase>;
  - def Type : DeclNode<Named, "types", 1>;
    - def TypedefName : DeclNode<Type, "typedefs", 1>;
      - [x] def Typedef : DeclNode<TypedefName>;
      - [x] def TypeAlias : DeclNode<TypedefName>;
    - def Tag : DeclNode<Type, "tag types", 1>, DeclContext;
      - [x] def Enum : DeclNode<Tag, "enums">;
      - def Record : DeclNode<Tag, "structs, unions, classes">;
        - [x] def CXXRecord : DeclNode<Record, "classes">;
          - [x] def ClassTemplateSpecialization : DeclNode<CXXRecord>;
            - [x] def ClassTemplatePartialSpecialization
                    : DeclNode<ClassTemplateSpecialization>;
  - def Value : DeclNode<Named, "value declarations", 1>;
    - [x] def EnumConstant : DeclNode<Value, "enumerators">;
    - def Declarator : DeclNode<Value, "declarators", 1>;
      - [x] def Function : DeclNode<Declarator, "functions">, DeclContext;
        - [x] def CXXDeductionGuide : DeclNode<Function>;
        - [x] def CXXMethod : DeclNode<Function>;
          - [x] def CXXConstructor : DeclNode<CXXMethod>;
          - [x] def CXXDestructor : DeclNode<CXXMethod>;
          - [x] def CXXConversion : DeclNode<CXXMethod>;
      - [x] def Var : DeclNode<Declarator, "variables">;
        - [x] def VarTemplateSpecialization : DeclNode<Var>;
          - [x] def VarTemplatePartialSpecialization
                  : DeclNode<VarTemplateSpecialization>;
  - def Template : DeclNode<Named, "templates", 1>;
    - def RedeclarableTemplate : DeclNode<Template, "redeclarable templates", 1>;
      - [x] def FunctionTemplate : DeclNode<RedeclarableTemplate>;
      - [x] def ClassTemplate : DeclNode<RedeclarableTemplate>;
      - [x] def VarTemplate : DeclNode<RedeclarableTemplate>;
      - [x] def TypeAliasTemplate : DeclNode<RedeclarableTemplate>;
    - [x] def Concept : DeclNode<Template>;
  - def BaseUsing : DeclNode<Named, "", 1>;
    - [-] def Using : DeclNode<BaseUsing>;
    - [-] def UsingEnum : DeclNode<BaseUsing>;
  - [-] def UnresolvedUsingIfExists : DeclNode<Named>;
- [x] def LinkageSpec : DeclNode<Decl>, DeclContext;
- [?] def ImplicitConceptSpecialization : DeclNode<Decl>;

Informal
- [ ] Operator crap
- [ ] Static member variable init
- [ ] Friends

Legend
- [ ] TODO
- [x] Handled
- [-] Won't handle
- [?] Don't know how to produce this node as a direct child of TranslationUnitDecl
