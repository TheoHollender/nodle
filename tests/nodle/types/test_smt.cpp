#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/io/file.hpp"
#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"
#include "nodle/types/check.hpp"
#include "nodle/types/diagnostic.hpp"
#include "nodle/types/environment.hpp"
#include "nodle/types/smt.hpp"
#include "nodle/types/verify.hpp"

using namespace nodle::types;
using nodle::io::SourceFile;
using Status = SmtResult::Status;

namespace {

class SmtTest : public ::testing::Test {
protected:
  Environment env_;
  Diagnostics diagnostics_;
  Globals globals_;
  std::unique_ptr<nodle::ast::Program> program_;
  std::unique_ptr<Checker> checker_;
  std::unique_ptr<Smt> smt_;
  Ctx ctx_;
  ValP goal_;

  // Binds the parameters and the hypotheses of the lemma `L` of `source`, and
  // asks whether they imply its goal.
  SmtResult ask(const std::string &source, const Certificate *only = nullptr) {
    auto file = SourceFile::from_string("prog.nodle", source);
    auto tokens = nodle::lexer::Lexer().lex(file);
    program_ = nodle::parser::Parser().parse(
        std::make_shared<nodle::parser::ParserContext>(std::move(tokens)));
    env_.add({program_.get()}, diagnostics_);
    globals_ = verify(env_, diagnostics_);
    EXPECT_FALSE(diagnostics_.has_errors());

    const GlobalEntry &lemma = *env_.find("L");
    std::size_t arity = lemma.lemma->params.size();
    for (const auto &member : lemma.lemma->statements) {
      arity +=
          dynamic_cast<const nodle::ast::SuchThat *>(member.get()) != nullptr;
    }
    checker_ = std::make_unique<Checker>(globals_);
    smt_ = std::make_unique<Smt>(checker_->normalizer());
    goal_ = checker_->eval(ctx_, globals_.at("L").type);
    for (std::size_t i = 0; i < arity; i++) {
      const auto *pi = goal_->as<val::Pi>();
      ctx_ = ctx_.bind(pi->name, pi->domain);
      goal_ = checker_->normalizer().apply(pi->codomain, ctx_.env.back());
    }
    return smt_->prove(ctx_, goal_, only);
  }
};

const std::string le_trans = "lemma L(a: int, b: int, c: int):\n"
                             "  such that (a <= b)\n"
                             "  such that (b <= c)\n"
                             "  prove (a <= c) with proof\n"
                             "    use z3()\n";

} // namespace

TEST_F(SmtTest, ALinearGoalIsProvedFromTheHypotheses) {
  SmtResult result = ask(le_trans);

  ASSERT_EQ(result.status, Status::Proved);
  // a, b, c are levels 0 to 2; both hypotheses are needed.
  EXPECT_EQ(result.cert->hypotheses, (std::vector<std::size_t>{3, 4}));
}

TEST_F(SmtTest, TheCertificateOnlyListsTheHypothesesUsed) {
  SmtResult result = ask("lemma L(a: int, b: int):\n"
                         "  such that (b <= 0)\n"
                         "  such that (a <= 1)\n"
                         "  prove (a < 2) with proof\n"
                         "    use z3()\n");

  ASSERT_EQ(result.status, Status::Proved);
  EXPECT_EQ(result.cert->hypotheses, (std::vector<std::size_t>{3}));
}

TEST_F(SmtTest, ACertificateCanBeReplayed) {
  Certificate needed{{3, 4}};
  EXPECT_EQ(ask(le_trans, &needed).status, Status::Proved);
}

TEST_F(SmtTest, AReplayWithoutAHypothesisFails) {
  Certificate partial{{3}};
  EXPECT_EQ(ask(le_trans, &partial).status, Status::Refuted);
}

TEST_F(SmtTest, ANonlinearGoalIsProved) {
  SmtResult result = ask("lemma L(n: int):\n"
                         "  such that (n >= 1)\n"
                         "  prove (n * n >= n) with proof\n"
                         "    use z3()\n");

  EXPECT_EQ(result.status, Status::Proved);
}

TEST_F(SmtTest, AFalseGoalHasACounterexample) {
  SmtResult result = ask("lemma L(a: int):\n"
                         "  such that (a + 1 == 3)\n"
                         "  prove (a == 3) with proof\n"
                         "    use z3()\n");

  ASSERT_EQ(result.status, Status::Refuted);
  EXPECT_EQ(result.detail, "a = 2");
}

TEST_F(SmtTest, DivisionRoundsTowardZeroAsInCpp) {
  // z3's own `div` would give -4 and 1.
  SmtResult result = ask("lemma L(a: int):\n"
                         "  such that (a == 0 - 7)\n"
                         "  prove (a / 2 == 0 - 3 && a % 2 == 0 - 1) with "
                         "proof\n"
                         "    use z3()\n");

  EXPECT_EQ(result.status, Status::Proved);
}

TEST_F(SmtTest, AnOpaqueTermIsOneConstantPerNormalForm) {
  // p.x is opaque to z3, but the same term on both sides.
  SmtResult result = ask("class P(x: int):\n"
                         "  val y: int = x\n"
                         "lemma L(p: P, q: P):\n"
                         "  such that (p.x <= q.x)\n"
                         "  prove (p.x < q.x + 1) with proof\n"
                         "    use z3()\n");

  EXPECT_EQ(result.status, Status::Proved);
}

TEST_F(SmtTest, DistinctOpaqueTermsAreUnrelated) {
  SmtResult result = ask("class P(x: int):\n"
                         "  val y: int = x\n"
                         "lemma L(p: P, q: P):\n"
                         "  prove (p.x <= q.x) with proof\n"
                         "    use z3()\n");

  EXPECT_EQ(result.status, Status::Refuted);
}

TEST_F(SmtTest, AGoalOutsideArithmeticIsUnknown) {
  SmtResult result = ask("class P(x: int):\n"
                         "  val y: int = x\n"
                         "lemma L(p: P, q: P):\n"
                         "  prove (p == q) with proof\n"
                         "    use z3()\n");

  ASSERT_EQ(result.status, Status::Unknown);
  EXPECT_EQ(result.detail, "z3 cannot express the goal");
}

TEST_F(SmtTest, ABooleanTestIsTranslated) {
  SmtResult result = ask("def le(a: int, b: int): bool = a <= b\n"
                         "lemma L(a: int):\n"
                         "  such that (a >= 0)\n"
                         "  prove (le(0, a) == true) with proof\n"
                         "    use z3()\n");

  EXPECT_EQ(result.status, Status::Proved);
}
