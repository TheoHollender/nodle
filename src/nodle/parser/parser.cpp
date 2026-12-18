
#include "nodle/parser/parser.hpp"
#include "nodle/ast/ast.hpp"
#include <string>

using namespace nodle::io;
using namespace nodle::ast;
using namespace nodle::lexer;
using namespace nodle::parser;

template <typename T> using ptr = std::unique_ptr<T>;
template <typename T> using result = rules::ParseResult<ptr<T>>;

namespace {

using ArgumentsList = std::tuple<Token, vec_ptr<Expression>, Token>;

result<Expression> object(ParserContextPtr ptr);
rules::ParseResult<ArgumentsList> arguments(ParserContextPtr ptr);
result<Expression> parenthesized(ParserContextPtr ptr);
result<Expression> term(ParserContextPtr ptr);
result<Expression> expr_times(ParserContextPtr ptr);
result<Expression> expr_addition(ParserContextPtr ptr);
result<Expression> expr_comparison(ParserContextPtr ptr);
result<Expression> expr_bool(ParserContextPtr ptr);
result<Expression> expr_follows(ParserContextPtr ptr);
result<Expression> expr_arrow(ParserContextPtr ptr);
result<Expression> expr(ParserContextPtr ptr);

result<Type> type(ParserContextPtr ptr);
rules::ParseResult<Proof> proof(ParserContextPtr ptr);

rules::ParseResult<Params> params(ParserContextPtr ptr);

auto make_interior_arguments_list_rule() {
  auto argument = rules::CallRule<ptr<Expression>, expr>("expr");
  auto other_arg =
      (rules::TokenRule{D_COMMA} >> argument)
          .map<ptr<Expression>>([](std::tuple<Token, ptr<Expression>> x) {
            return std::move(std::get<1>(x));
          });

  auto all_args =
      (argument >> other_arg.many())
          .map<vec_ptr<Expression>>(
              [](std::tuple<ptr<Expression>, vec_ptr<Expression>> x) {
                ptr<Expression> &lhs = std::get<0>(x);
                vec_ptr<Expression> &rhs = std::get<1>(x);

                vec_ptr<Expression> res;
                res.push_back(std::move(lhs));
                for (auto &of_rhs : rhs) {
                  res.push_back(std::move(of_rhs));
                }

                return res;
              });

  return all_args;
}
auto make_arguments_list_rule() {
  auto all_args = make_interior_arguments_list_rule();

  return (rules::TokenRule{D_LPAREN} >> (~all_args) >>
          rules::TokenRule{D_RPAREN})
      .map<ArgumentsList>(
          [](std::tuple<Token, std::optional<vec_ptr<Expression>>, Token> x) {
            Token lparen = std::get<0>(x);
            auto &internal = std::get<1>(x);
            Token rparen = std::get<2>(x);

            if (internal.has_value()) {
              return std::make_tuple(lparen, std::move(internal.value()),
                                     rparen);
            }

            return std::make_tuple(lparen, vec_ptr<Expression>(), rparen);
          });
}

auto make_object_rule() {
  auto first =
      (rules::TokenRule{I_IDENTIFIER}.map<ptr<Expression>>([](Token tok) {
        return std::make_unique<Var>(tok.source_location(),
                                     std::string(tok.text()));
      })) |
      (rules::TokenRule{K_SELF}.map<ptr<Expression>>([](Token tok) {
        return std::make_unique<Self>(tok.source_location());
      }));

  using FieldAccessType = Token;
  using CallType = ArgumentsList;

  auto field_access =
      (rules::TokenRule{D_DOT} >> rules::TokenRule{I_IDENTIFIER})
          .map<FieldAccessType>(
              [](std::tuple<Token, Token> x) { return std::get<1>(x); });
  auto call = rules::CallRule<ArgumentsList, arguments>("arguments");

  using AccessAndCallsType =
      std::vector<std::variant<FieldAccessType, CallType>>;
  auto accesses_and_calls = (field_access | call).many();

  return (first >> accesses_and_calls)
      .map<ptr<Expression>>(
          [](std::tuple<ptr<Expression>, AccessAndCallsType> x) {
            ptr<Expression> expr = std::move(std::get<0>(x));

            for (auto &modifier : std::get<1>(x)) {
              if (modifier.index() == 0) {
                Token field = std::get<0>(modifier);
                expr = std::make_unique<FieldAccess>(std::move(expr),
                                                     field.source_location(),
                                                     std::string(field.text()));
              } else {
                auto &call_modifier = std::get<1>(modifier);

                expr = std::make_unique<Call>(
                    std::move(expr), std::move(std::get<1>(call_modifier)),
                    std::get<2>(call_modifier).source_location());
              }
            }

            return expr;
          });
}

// '(' expr ( ':' expr  |  (',' expr)* ) ')'
//
//   (e)          -> e            (location extended to the parens)
//   (e1, e2, e3) -> ETuple{e1, e2, e3}   (flat, any length >= 2)
//   (e : T)      -> Annotation{e, T}
auto make_parenthesized_rule() {
  auto element = rules::CallRule<ptr<Expression>, expr>("expr");

  // ':' T   (one type, then the ')' must follow)
  auto annotation_type =
      (rules::TokenRule{D_COLON} >> element)
          .map<ptr<Type>>([](std::tuple<Token, ptr<Expression>> x) {
            return std::move(std::get<1>(x));
          });

  // (',' e)*   -- a loop, NOT recursion: collects e2, e3, ... flat
  auto more_elements =
      (rules::TokenRule{D_COMMA} >> element)
          .map<ptr<Expression>>([](std::tuple<Token, ptr<Expression>> x) {
            return std::move(std::get<1>(x));
          })
          .many();

  // index 0: annotation type, index 1: the other tuple elements
  using Tail = std::variant<ptr<Type>, vec_ptr<Expression>>;

  return (rules::TokenRule{D_LPAREN} >> element >>
          (annotation_type | more_elements) >> rules::TokenRule{D_RPAREN})
      .map<ptr<Expression>>(
          [](std::tuple<Token, ptr<Expression>, Tail, Token> x)
              -> ptr<Expression> {
            auto &[lparen, first, tail, rparen] = x;

            if (tail.index() == 0) { // (e : T)
              return std::make_unique<Annotation>(
                  lparen.source_location(), std::move(first),
                  std::move(std::get<0>(tail)), rparen.source_location());
            }

            auto &others = std::get<1>(tail);
            if (others.empty()) { // (e)
              first->extend(lparen.source_location());
              first->extend(rparen.source_location());
              return std::move(first);
            }

            // (e1, e2, ..., en)
            vec_ptr<Expression> values;
            values.push_back(std::move(first));
            for (auto &value : others) {
              values.push_back(std::move(value));
            }
            return std::make_unique<ETuple>(lparen.source_location(),
                                            std::move(values),
                                            rparen.source_location());
          });
}

auto make_term_rule() {
  auto int_literal =
      rules::TokenRule{L_INT}.map<std::unique_ptr<Expression>>([](Token tok) {
        return std::make_unique<EInteger>(
            tok.source_location(), std::atoi(std::string(tok.text()).c_str()));
      });
  auto true_literal =
      rules::TokenRule{L_TRUE}.map<std::unique_ptr<Expression>>([](Token tok) {
        return std::make_unique<EBool>(tok.source_location(), true);
      });
  auto false_literal =
      rules::TokenRule{L_FALSE}.map<std::unique_ptr<Expression>>([](Token tok) {
        return std::make_unique<EBool>(tok.source_location(), false);
      });
  auto not_literal =
      (rules::TokenRule{O_NOT} >>
       rules::CallRule<ptr<Expression>, term>("term"))
          .map<ptr<Expression>>(
              [](std::tuple<Token, ptr<Expression>> not_and_subexpr) {
                Token tok = std::get<0>(not_and_subexpr);
                ptr<Expression> expr = std::move(std::get<1>(not_and_subexpr));
                return std::make_unique<Not>(tok.source_location(),
                                             std::move(expr));
              });
  auto type_keyword = (rules::TokenRule{K_INT} | rules::TokenRule{K_BOOL})
                          .map<ptr<Expression>>([](Token tok) {
                            return std::make_unique<Var>(
                                tok.source_location(), std::string(tok.text()));
                          });

  // `Type`, the type of types
  auto universe = rules::TokenRule{K_TYPE}.map<ptr<Expression>>([](Token tok) {
    return std::make_unique<Universe>(tok.source_location());
  });

  return int_literal | true_literal | false_literal | type_keyword | universe |
         rules::CallRule<ptr<Expression>, object>("object") | not_literal |
         rules::CallRule<ptr<Expression>, parenthesized>("parenthesized");
}

BinOp binop_of_token(Token &tok) {
  switch (tok.token_type()) {
  case O_PLUS:
    return BinOp::Add;
  case O_MINUS:
    return BinOp::Sub;
  case O_TIMES:
    return BinOp::Mul;
  case O_DIVIDE:
    return BinOp::Div;
  case O_MODULO:
    return BinOp::Mod;
  case O_EQUAL:
    return BinOp::Eq;
  case O_DIFFERENT:
    return BinOp::Neq;
  case O_LESS_THAN:
    return BinOp::Lt;
  case O_LESS_EQUAL:
    return BinOp::Le;
  case O_GREATER_THAN:
    return BinOp::Gt;
  case O_GREATER_EQUAL:
    return BinOp::Ge;
  case O_AND:
    return BinOp::And;
  case O_OR:
    return BinOp::Or;
  case O_XOR:
    return BinOp::Xor;
  default:
    break;
  }

  throw std::runtime_error("Unknown binary operation.");
}

template <auto NextFunc>
auto make_expr_of_binop(auto TokensOfStage, std::string next_func) {
  auto next_rule = rules::CallRule<ptr<Expression>, NextFunc>{next_func};
  auto steps_rule = (TokensOfStage >> next_rule).many();

  using Steps = std::vector<std::tuple<Token, ptr<Expression>>>;

  return (next_rule >> steps_rule)
      .template map<ptr<Expression>>([](std::tuple<ptr<Expression>, Steps> x) {
        ptr<Expression> expr = std::move(std::get<0>(x));
        auto &ops = std::get<1>(x);

        for (auto &[tok_op, rhs] : ops) {
          expr = std::make_unique<EBinOp>(binop_of_token(tok_op),
                                          std::move(expr), std::move(rhs));
        }

        return expr;
      });
}

auto make_expr_times_rule() {
  return make_expr_of_binop<term>(rules::TokenRule{O_TIMES} |
                                      rules::TokenRule{O_DIVIDE} |
                                      rules::TokenRule{O_MODULO},
                                  "term");
}
auto make_expr_addition_rule() {
  return make_expr_of_binop<expr_times>(
      rules::TokenRule{O_PLUS} | rules::TokenRule{O_MINUS}, "expr_times");
}
auto make_expr_comparison_rule() {
  return make_expr_of_binop<expr_addition>(
      rules::TokenRule{O_EQUAL} | rules::TokenRule{O_DIFFERENT} |
          rules::TokenRule{O_LESS_THAN} | rules::TokenRule{O_LESS_EQUAL} |
          rules::TokenRule{O_GREATER_THAN} | rules::TokenRule{O_GREATER_EQUAL},
      "expr_addition");
}
auto make_expr_bool_rule() {
  return make_expr_of_binop<expr_comparison>(rules::TokenRule{O_OR} |
                                                 rules::TokenRule{O_AND} |
                                                 rules::TokenRule{O_XOR},
                                             "expr_comparison");
}

// expr_bool ( 'follows' IDENT arguments )?
//
//   e                       -> e
//   e follows P(a1, ..., an) -> Follows{e, "P", [a1..an]}
auto make_expr_follows_rule() {
  auto follows_tail = rules::TokenRule{K_FOLLOWS} >>
                      rules::TokenRule{I_IDENTIFIER} >>
                      rules::CallRule<ArgumentsList, arguments>{"arguments"};

  return (rules::CallRule<ptr<Expression>, expr_bool>{"expr_bool"} >>
          ~follows_tail)
      .map<ptr<Expression>>([](auto x) -> ptr<Expression> {
        auto &[lhs, tail] = x;

        if (!tail.has_value()) {
          return std::move(lhs);
        }

        // `arguments` is (lparen, args, rparen), flattened by `>>`
        auto &[follows, property, lparen, args, rparen] = tail.value();

        return std::make_unique<Follows>(
            std::move(lhs), std::string(property.text()), std::move(args),
            rparen.source_location());
      });
}

// expr_follows ( '->' expr )?          (right associative)
//
//   A             -> A
//   A -> B        -> Forall{[_: A], B}        (Forall::arrow)
//   A -> B -> C   -> Forall{[_: A], Forall{[_: B], C}}
auto make_expr_arrow_rule() {
  auto codomain =
      (rules::TokenRule{D_ARROW} >>
       rules::CallRule<ptr<Expression>, expr>{"expr"})
          .map<ptr<Expression>>([](std::tuple<Token, ptr<Expression>> x) {
            return std::move(std::get<1>(x));
          });

  return (rules::CallRule<ptr<Expression>, expr_follows>{"expr_follows"} >>
          ~codomain)
      .map<ptr<Expression>>([](auto x) -> ptr<Expression> {
        auto &[domain, codomain] = x;

        if (!codomain.has_value()) {
          return std::move(domain);
        }

        return Forall::arrow(std::move(domain), std::move(codomain.value()));
      });
}

auto make_expr_rule() {
  auto iff_expr =
      (rules::TokenRule{K_IF} >>
       rules::CallRule<ptr<Expression>, expr>("expr") >>
       rules::TokenRule{K_THEN} >>
       rules::CallRule<ptr<Expression>, expr>("expr") >>
       rules::TokenRule{K_ELSE} >>
       rules::CallRule<ptr<Expression>, expr>("expr"))
          .map<ptr<Expression>>([](auto iff_data) {
            return std::make_unique<If>(std::get<0>(iff_data).source_location(),
                                        std::move(std::get<1>(iff_data)),
                                        std::move(std::get<3>(iff_data)),
                                        std::move(std::get<5>(iff_data)));
          });

  // '(' params ')'  -- flattened into (lparen, params, rparen) by `>>`
  auto binders = rules::TokenRule{D_LPAREN} >>
                 rules::CallRule<Params, params>{"params"} >>
                 rules::TokenRule{D_RPAREN};
  auto body = rules::CallRule<ptr<Expression>, expr>{"expr"};

  // forall (x: A, y: B). body
  auto forall_expr =
      (rules::TokenRule{K_FORALL} >> binders >> rules::TokenRule{D_DOT} >> body)
          .map<ptr<Expression>>([](auto x) -> ptr<Expression> {
            auto &[kw, lparen, binds, rparen, dot, e] = x;
            return std::make_unique<Forall>(kw.source_location(),
                                            std::move(binds), std::move(e));
          });

  // exists (x: A, y: B). body
  auto exists_expr =
      (rules::TokenRule{K_EXISTS} >> binders >> rules::TokenRule{D_DOT} >> body)
          .map<ptr<Expression>>([](auto x) -> ptr<Expression> {
            auto &[kw, lparen, binds, rparen, dot, e] = x;
            return std::make_unique<Exists>(kw.source_location(),
                                            std::move(binds), std::move(e));
          });

  // fun (x: A, y: B) => body
  auto lambda_expr =
      (rules::TokenRule{K_FUN} >> binders >> rules::TokenRule{D_FAT_ARROW} >>
       body)
          .map<ptr<Expression>>([](auto x) -> ptr<Expression> {
            auto &[kw, lparen, binds, rparen, arrow, e] = x;
            return std::make_unique<Lambda>(kw.source_location(),
                                            std::move(binds), std::move(e));
          });

  return iff_expr | forall_expr | exists_expr | lambda_expr |
         rules::CallRule<ptr<Expression>, expr_arrow>{"expr_arrow"};
}

// Types are expressions: `type` is only an alias of `expr`, kept so that call
// sites read naturally and the grammar graph has a `type` node.
auto make_type_rule() { return rules::CallRule<ptr<Expression>, expr>{"expr"}; }

auto make_proof_rule() {
  auto basic = (rules::TokenRule{D_LPAREN} >> rules::TokenRule{D_RPAREN})
                   .map<nodle::io::SourceLocation>([](auto x) {
                     return std::get<1>(x).source_location();
                   }) |
               (rules::TokenRule{K_USE} >> rules::TokenRule{I_IDENTIFIER} >>
                rules::CallRule<ArgumentsList, arguments>{"arguments"})
                   .map<ptr<Use>>([](auto content) {
                     auto use_tok = std::get<0>(content).source_location();
                     auto name = std::get<1>(content).text();
                     auto &expr = std::get<3>(content);
                     auto rparen = std::get<4>(content).source_location();

                     return std::make_unique<Use>(use_tok, std::string(name),
                                                  std::move(expr), rparen);
                   });
  auto rest = (rules::TokenRule{D_SEMICOLON} >> basic)
                  .map<std::variant<nodle::io::SourceLocation, ptr<Use>>>(
                      [](auto x) { return std::move(std::get<1>(x)); });

  return (basic >> rest.many()).map<Proof>([](auto x) {
    auto &rhs = std::get<1>(x);
    rhs.insert(rhs.begin(), std::move(std::get<0>(x)));

    Proof proof;
    for (auto &v : rhs) {
      if (v.index() == 1) {
        proof.emplace_back(std::move(std::get<1>(v)));
      }
    }

    return proof;
  });
}

auto make_params_rule() {
  // param := IDENT ':' expr        ('_' gives an anonymous Param)
  //
  //   x: int   -> Param{"x", int}
  //   _: int   -> Param{int}        (is_anonymous())
  auto basic = (rules::TokenRule{I_IDENTIFIER} >> rules::TokenRule{D_COLON} >>
                rules::CallRule<ptr<Expression>, expr>{"expr"})
                   .map<ptr<Param>>([](auto x) {
                     auto &[ident, colon, type] = x;

                     if (ident.text() == "_") {
                       auto param = std::make_unique<Param>(std::move(type));
                       param->extend(ident.source_location());
                       return param;
                     }

                     return std::make_unique<Param>(ident.source_location(),
                                                    std::string(ident.text()),
                                                    std::move(type));
                   });

  auto rest =
      (rules::TokenRule{D_COMMA} >> basic)
          .map<ptr<Param>>([](auto x) { return std::move(std::get<1>(x)); })
          .many();

  return (~(basic >> rest)).map<Params>([](auto x) {
    Params res;

    if (x.has_value()) {
      auto &xv = x.value();

      res.push_back(std::move(std::get<0>(xv)));

      for (auto &xve : std::get<1>(xv)) {
        res.push_back(std::move(xve));
      }
    }

    return res;
  });
}

auto make_function_rule() {
  auto props = (rules::TokenRule{K_SUCH} >> rules::TokenRule{K_THAT} >>
                rules::CallRule<ptr<Expression>, expr>{"expr"})
                   .map<ptr<Expression>>(
                       [](auto x) { return std::move(std::get<2>(x)); })
                   .many();
  auto definition =
      (rules::TokenRule{K_DEF} >> rules::TokenRule{I_IDENTIFIER} >>
       rules::TokenRule{D_LPAREN} >>
       rules::CallRule<Params, params>{"params"} >>
       rules::TokenRule{D_RPAREN} >> rules::TokenRule{D_COLON} >>
       rules::CallRule<ptr<Type>, type>{"type"} >> rules::TokenRule{D_ASSIGN} >>
       props >> rules::CallRule<ptr<Expression>, expr>{"expr"})
          .map<Function>([](auto x) {
            auto &[def, ident, lparen, params, rparen, colon, rett, assgn, such,
                   e] = x;

            Function f(def.source_location() | e->source_location);
            f.body = std::move(e);
            f.conditions = std::move(such);
            f.equivalence = {};
            f.is_override = false;
            f.name = std::string(ident.text());
            f.params = std::move(params);
            f.return_type = std::move(rett);
            return f;
          });

  auto overriden =
      (rules::TokenRule{K_OVERRIDE} >> definition >>
       rules::TokenRule{K_PROVE} >> rules::TokenRule{K_EQUIVALENCE} >>
       rules::CallRule<Proof, proof>{"proof"})
          .map<Function>([](auto x) {
            auto &[override, func, prove, equi, prf] = x;
            func.extend(override.source_location());
            func.extend(equi.source_location());
            for (auto &use : prf) {
              func.extend(use->source_location);
            }
            func.is_override = true;
            func.equivalence = {std::move(prf)};
            return std::move(func);
          });

  return definition | overriden;
}

auto make_such_that_rule() {
  return (rules::TokenRule{K_SUCH} >> rules::TokenRule{K_THAT} >>
          rules::CallRule<ptr<Expression>, expr>{"expr"})
      .map<ptr<Member>>([](auto x) {
        auto &[such, that, prop] = x;

        return std::make_unique<SuchThat>(such.source_location(),
                                          std::move(prop));
      });
}
auto make_prove_with_rule() {
  return (rules::TokenRule{K_PROVE} >>
          rules::CallRule<ptr<Expression>, expr>{"expr"} >>
          rules::TokenRule{K_WITH} >> rules::TokenRule{K_PROOF} >>
          rules::CallRule<Proof, proof>{"proof"})
      .map<ptr<Member>>([](auto x) {
        auto &[prove, prop, with, prf, prf_w] = x;

        return std::make_unique<Prove>(prove.source_location(), std::move(prop),
                                       std::move(prf_w));
      });
}
auto make_val_decl_rule() {
  return (rules::TokenRule{K_VAL} >> rules::TokenRule{I_IDENTIFIER} >>
          rules::TokenRule{D_COLON} >> rules::CallRule<ptr<Type>, type>{"type"})
      .map<ptr<Member>>([](auto x) {
        auto &[val, ident, comma, type] = x;

        return std::make_unique<ValDecl>(
            val.source_location(), std::string(ident.text()), std::move(type));
      });
}
// 'val' IDENT ':' type ( '=' expr )?
//
//   val x: T       -> ValDecl, a field the constructor takes
//   val x: T = e   -> ValDef, a field computed from the others
auto make_class_val_rule() {
  auto initializer =
      (rules::TokenRule{D_ASSIGN} >>
       rules::CallRule<ptr<Expression>, expr>{"expr"})
          .map<ptr<Expression>>([](std::tuple<Token, ptr<Expression>> x) {
            return std::move(std::get<1>(x));
          });

  return (rules::TokenRule{K_VAL} >> rules::TokenRule{I_IDENTIFIER} >>
          rules::TokenRule{D_COLON} >>
          rules::CallRule<ptr<Type>, type>{"type"} >> ~initializer)
      .map<ptr<Member>>([](auto x) -> ptr<Member> {
        auto &[val, ident, colon, type, value] = x;

        if (!value.has_value()) {
          return std::make_unique<ValDecl>(val.source_location(),
                                           std::string(ident.text()),
                                           std::move(type));
        }
        return std::make_unique<ValDef>(
            val.source_location(), std::string(ident.text()), std::move(type),
            std::move(value.value()));
      });
}
auto make_class_member_rule() {
  auto func_member =
      (rules::TokenRule{K_METHOD} >> make_function_rule())
          .map<ptr<Member>>([](auto f) {
            return std::make_unique<Method>(std::move(std::get<1>(f)));
          });

  return func_member | make_class_val_rule() | make_such_that_rule() |
         make_prove_with_rule();
}

template <typename T> auto make_many1_rule(auto base) {
  return (base >> (base.many())).template map<vec_ptr<T>>([](auto x) {
    auto &[b0, bs] = x;
    bs.insert(bs.begin(), std::move(b0));

    return std::move(bs);
  });
}

auto make_property_rule() {
  auto requirements =
      make_many1_rule<Member>(make_such_that_rule() | make_val_decl_rule());

  return (rules::TokenRule{K_PROPERTY} >> rules::TokenRule{I_IDENTIFIER} >>
          rules::TokenRule{D_LPAREN} >>
          rules::CallRule<Params, params>{"params"} >>
          rules::TokenRule{D_RPAREN} >> rules::TokenRule{D_COLON} >>
          requirements)
      .map<ptr<Declaration>>([](auto x) {
        auto &[kprop, ident, lparen, params, rparen, comma, reqs] = x;

        ptr<PropertyDecl> prop = std::make_unique<PropertyDecl>(
            kprop.source_location() | reqs.back()->source_location);
        prop->name = std::string(ident.text());
        prop->params = std::move(params);
        prop->requirements = std::move(reqs);
        return prop;
      });
}
auto make_lemma_rule() {
  auto statements =
      make_many1_rule<Member>(make_such_that_rule() | make_prove_with_rule());

  return (rules::TokenRule{K_LEMMA} >> rules::TokenRule{I_IDENTIFIER} >>
          rules::TokenRule{D_LPAREN} >>
          rules::CallRule<Params, params>{"params"} >>
          rules::TokenRule{D_RPAREN} >> rules::TokenRule{D_COLON} >> statements)
      .map<ptr<Declaration>>([](auto x) {
        auto &[klemma, ident, lparen, params, rparen, comma, sttms] = x;

        ptr<LemmaDecl> prop = std::make_unique<LemmaDecl>(
            klemma.source_location() | sttms.back()->source_location);
        prop->name = std::string(ident.text());
        prop->params = std::move(params);
        prop->statements = std::move(sttms);
        return prop;
      });
}
auto make_class_rule() {
  auto members = make_many1_rule<Member>(make_class_member_rule());

  return (rules::TokenRule{K_CLASS} >> rules::TokenRule{I_IDENTIFIER} >>
          rules::TokenRule{D_LPAREN} >>
          rules::CallRule<Params, params>{"params"} >>
          rules::TokenRule{D_RPAREN} >> rules::TokenRule{D_COLON} >> members)
      .map<ptr<Declaration>>([](auto x) {
        auto &[kclass, ident, lparen, params, rparen, comma, membs] = x;

        ptr<ClassDecl> prop = std::make_unique<ClassDecl>(
            kclass.source_location() | membs.back()->source_location);
        prop->name = std::string(ident.text());
        prop->params = std::move(params);
        prop->members = std::move(membs);
        return prop;
      });
}

auto make_declaration_rule() {
  auto func_declaration = make_function_rule().map<ptr<Declaration>>(
      [](auto x) { return std::make_unique<FunctionDecl>(std::move(x)); });

  return make_property_rule() | make_lemma_rule() | make_class_rule() |
         func_declaration;
}
auto make_program_rule() {
  return make_many1_rule<Declaration>(make_declaration_rule())
      .map<ptr<Program>>([](auto x) {
        ptr<Program> prog = std::make_unique<Program>(
            x[0]->source_location | x.back()->source_location);
        prog->decls = std::move(x);

        return prog;
      });
}

static const auto object_rule = make_object_rule();
static const auto arguments_rule = make_arguments_list_rule();
static const auto parenthesized_rule = make_parenthesized_rule();
static const auto term_rule = make_term_rule();
static const auto expr_times_rule = make_expr_times_rule();
static const auto expr_addition_rule = make_expr_addition_rule();
static const auto expr_comparison_rule = make_expr_comparison_rule();
static const auto expr_bool_rule = make_expr_bool_rule();
static const auto expr_follows_rule = make_expr_follows_rule();
static const auto expr_arrow_rule = make_expr_arrow_rule();
static const auto expr_rule = make_expr_rule();
static const auto type_rule = make_type_rule();
static const auto proof_rule = make_proof_rule();
static const auto params_rule = make_params_rule();
static const auto program_rule = make_program_rule();

result<Expression> object(ParserContextPtr ctx) {
  return object_rule.parse(ctx);
}
rules::ParseResult<ArgumentsList> arguments(ParserContextPtr ptr) {
  return arguments_rule.parse(ptr);
}
result<Expression> parenthesized(ParserContextPtr ctx) {
  return parenthesized_rule.parse(ctx);
}
result<Expression> term(ParserContextPtr ctx) { return term_rule.parse(ctx); }
result<Expression> expr_times(ParserContextPtr ctx) {
  return expr_times_rule.parse(ctx);
}
result<Expression> expr_addition(ParserContextPtr ctx) {
  return expr_addition_rule.parse(ctx);
}
result<Expression> expr_comparison(ParserContextPtr ctx) {
  return expr_comparison_rule.parse(ctx);
}
result<Expression> expr_bool(ParserContextPtr ctx) {
  return expr_bool_rule.parse(ctx);
}
result<Expression> expr_follows(ParserContextPtr ctx) {
  return expr_follows_rule.parse(ctx);
}
result<Expression> expr_arrow(ParserContextPtr ctx) {
  return expr_arrow_rule.parse(ctx);
}
result<Expression> expr(ParserContextPtr ctx) { return expr_rule.parse(ctx); }

result<Type> type(ParserContextPtr ctx) { return type_rule.parse(ctx); }
rules::ParseResult<Proof> proof(ParserContextPtr ptr) {
  return proof_rule.parse(ptr);
}

rules::ParseResult<Params> params(ParserContextPtr ptr) {
  return params_rule.parse(ptr);
}

}; // namespace

std::unique_ptr<nodle::ast::Program>
nodle::parser::Parser::parse(nodle::parser::ParserContextPtr context) {
  if (context->remaining() == 0) {
    throw context->unexpected();
  }

  auto result = program_rule.parse(context);
  if (!result.has_value() || context->remaining() != 0) {
    throw context->unexpected();
  }

  return std::move(*result);
}

nodle::parser::graph::ParserGraph nodle::parser::Parser::generate_graph() {
  nodle::parser::graph::ParserGraph graph;

  std::string object_rule_name = "object";
  auto object_graph = object_rule.generate_graph(graph, object_rule_name);
  graph.add_attribute(object_graph.start_node, "start");
  graph.add_attribute(object_graph.end_node, "end");
  graph.add_label(object_graph.start_node, "object#start");
  graph.add_label(object_graph.end_node, "object#end");

  std::string arguments_rule_name = "arguments";
  auto arguments_graph =
      arguments_rule.generate_graph(graph, arguments_rule_name);
  graph.add_attribute(arguments_graph.start_node, "start");
  graph.add_attribute(arguments_graph.end_node, "end");
  graph.add_label(arguments_graph.start_node, "arguments#start");
  graph.add_label(arguments_graph.end_node, "arguments#end");

  std::string parenthesized_rule_name = "parenthesized";
  auto parenthesized_graph =
      parenthesized_rule.generate_graph(graph, parenthesized_rule_name);
  graph.add_attribute(parenthesized_graph.start_node, "start");
  graph.add_attribute(parenthesized_graph.end_node, "end");
  graph.add_label(parenthesized_graph.start_node, "parenthesized#start");
  graph.add_label(parenthesized_graph.end_node, "parenthesized#end");

  std::string term_rule_name = "term";
  auto term_graph = term_rule.generate_graph(graph, term_rule_name);
  graph.add_attribute(term_graph.start_node, "start");
  graph.add_attribute(term_graph.end_node, "end");
  graph.add_label(term_graph.start_node, "term#start");
  graph.add_label(term_graph.end_node, "term#end");

  std::string expr_times_rule_name = "expr_times";
  auto expr_times_graph =
      expr_times_rule.generate_graph(graph, expr_times_rule_name);
  graph.add_attribute(expr_times_graph.start_node, "start");
  graph.add_attribute(expr_times_graph.end_node, "end");
  graph.add_label(expr_times_graph.start_node, "expr_times#start");
  graph.add_label(expr_times_graph.end_node, "expr_times#end");

  std::string expr_addition_rule_name = "expr_addition";
  auto expr_addition_graph =
      expr_addition_rule.generate_graph(graph, expr_addition_rule_name);
  graph.add_attribute(expr_addition_graph.start_node, "start");
  graph.add_attribute(expr_addition_graph.end_node, "end");
  graph.add_label(expr_addition_graph.start_node, "expr_addition#start");
  graph.add_label(expr_addition_graph.end_node, "expr_addition#end");

  std::string expr_comparison_rule_name = "expr_comparison";
  auto expr_comparison_graph =
      expr_comparison_rule.generate_graph(graph, expr_comparison_rule_name);
  graph.add_attribute(expr_comparison_graph.start_node, "start");
  graph.add_attribute(expr_comparison_graph.end_node, "end");
  graph.add_label(expr_comparison_graph.start_node, "expr_comparison#start");
  graph.add_label(expr_comparison_graph.end_node, "expr_comparison#end");

  std::string expr_bool_rule_name = "expr_bool";
  auto expr_bool_graph =
      expr_bool_rule.generate_graph(graph, expr_bool_rule_name);
  graph.add_attribute(expr_bool_graph.start_node, "start");
  graph.add_attribute(expr_bool_graph.end_node, "end");
  graph.add_label(expr_bool_graph.start_node, "expr_bool#start");
  graph.add_label(expr_bool_graph.end_node, "expr_bool#end");

  std::string expr_follows_rule_name = "expr_follows";
  auto expr_follows_graph =
      expr_follows_rule.generate_graph(graph, expr_follows_rule_name);
  graph.add_attribute(expr_follows_graph.start_node, "start");
  graph.add_attribute(expr_follows_graph.end_node, "end");
  graph.add_label(expr_follows_graph.start_node, "expr_follows#start");
  graph.add_label(expr_follows_graph.end_node, "expr_follows#end");

  std::string expr_arrow_rule_name = "expr_arrow";
  auto expr_arrow_graph =
      expr_arrow_rule.generate_graph(graph, expr_arrow_rule_name);
  graph.add_attribute(expr_arrow_graph.start_node, "start");
  graph.add_attribute(expr_arrow_graph.end_node, "end");
  graph.add_label(expr_arrow_graph.start_node, "expr_arrow#start");
  graph.add_label(expr_arrow_graph.end_node, "expr_arrow#end");

  std::string expr_rule_name = "expr";
  auto expr_graph = expr_rule.generate_graph(graph, expr_rule_name);
  graph.add_attribute(expr_graph.start_node, "start");
  graph.add_attribute(expr_graph.end_node, "end");
  graph.add_label(expr_graph.start_node, "expr#start");
  graph.add_label(expr_graph.end_node, "expr#end");

  std::string type_rule_name = "type";
  auto type_graph = type_rule.generate_graph(graph, type_rule_name);
  graph.add_attribute(type_graph.start_node, "start");
  graph.add_attribute(type_graph.end_node, "end");
  graph.add_label(type_graph.start_node, "type#start");
  graph.add_label(type_graph.end_node, "type#end");

  std::string proof_rule_name = "proof";
  auto proof_graph = proof_rule.generate_graph(graph, proof_rule_name);
  graph.add_attribute(proof_graph.start_node, "start");
  graph.add_attribute(proof_graph.end_node, "end");
  graph.add_label(proof_graph.start_node, "proof#start");
  graph.add_label(proof_graph.end_node, "proof#end");

  std::string params_rule_name = "params";
  auto params_graph = params_rule.generate_graph(graph, params_rule_name);
  graph.add_attribute(params_graph.start_node, "start");
  graph.add_attribute(params_graph.end_node, "end");
  graph.add_label(params_graph.start_node, "params#start");
  graph.add_label(params_graph.end_node, "params#end");

  std::string program_rule_name = "program";
  auto program_graph = program_rule.generate_graph(graph, program_rule_name);
  graph.add_attribute(program_graph.start_node, "start");
  graph.add_attribute(program_graph.end_node, "end");
  graph.add_label(program_graph.start_node, "program#start");
  graph.add_label(program_graph.end_node, "program#end");

  return graph;
}
