#include <gtest/gtest.h>

#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <argparse/argparse.hpp>

#include "nodle/cli/check.hpp"
#include "nodle/cli/codegen.hpp"
#include "nodle/cli/pipeline.hpp"
#include "nodle/cli/runner.hpp"
#include "nodle/io/file.hpp"

using nodle::cli::CheckCLI;
using nodle::cli::CodegenCLI;
using nodle::cli::Runners;
using nodle::io::SourceFile;

namespace {

bool contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

// Runs the check and codegen runners, as main.cpp does, on `files` with the
// command-line options `options`. Standard output is captured in `out_`.
class CheckRun : public ::testing::Test {
protected:
  std::ostringstream err_;
  std::ostringstream out_;
  std::shared_ptr<CheckCLI> check_ = std::make_shared<CheckCLI>(err_);

  bool run(const std::vector<std::string> &options,
           const std::vector<SourceFile::Ptr> &files) {
    Runners runners = {check_, std::make_shared<CodegenCLI>(check_)};

    argparse::ArgumentParser parser("nodle");
    parser.add_argument("files").remaining();
    for (auto &runner : runners) {
      runner->pre_argument_parser(parser);
    }
    std::vector<std::string> args = {"nodle"};
    args.insert(args.end(), options.begin(), options.end());
    parser.parse_args(args);
    for (auto &runner : runners) {
      runner->post_argument_parser(parser);
    }

    std::streambuf *cout = std::cout.rdbuf(out_.rdbuf());
    bool result = nodle::cli::run_pipeline(files, runners);
    std::cout.rdbuf(cout);
    return result;
  }
};

const SourceFile::Ptr lib = SourceFile::from_string(
    "lib.nodle", "lemma SqNonneg(a: int):\n"
                 "  prove (a * a >= 0) with proof use axiom()\n");

const SourceFile::Ptr prog = SourceFile::from_string(
    "prog.nodle", "lemma L(b: int):\n"
                  "  prove (b * b >= 0) with proof use SqNonneg(b)\n"
                  "def f(x: int): int = x + 1\n");

const SourceFile::Ptr recursive =
    SourceFile::from_string("prog.nodle", "def f(x: int): int = f(x)\n");

} // namespace

TEST_F(CheckRun, WithoutCheckNothingIsChecked) {
  EXPECT_TRUE(run({}, {recursive}));
  EXPECT_FALSE(check_->enabled());
  EXPECT_EQ(err_.str(), "");
}

TEST_F(CheckRun, AxiomsAreCountedPerFileAcrossTheCommandLine) {
  EXPECT_TRUE(run({"--check"}, {lib, prog}));
  EXPECT_TRUE(check_->passed());
  EXPECT_EQ(err_.str(), "lib.nodle: 1 axiom\nprog.nodle: 0 axioms\n");
}

TEST_F(CheckRun, AFailingCheckIsReportedWithItsLocation) {
  EXPECT_FALSE(run({"--check"}, {recursive}));
  EXPECT_FALSE(check_->passed());
  EXPECT_TRUE(contains(err_.str(),
                       "error: recursive definitions are not supported: "
                       "f -> f\n"));
  EXPECT_TRUE(contains(err_.str(), "prog.nodle:1:1"));
}

TEST_F(CheckRun, AFieldAccessIsChecked) {
  auto source =
      SourceFile::from_string("prog.nodle", "class P(x: int):\n"
                                            "  val y: int = x\n"
                                            "def f(p: P): int = p.x + p.y\n");
  EXPECT_TRUE(run({"--check"}, {source}));
  EXPECT_EQ(err_.str(), "prog.nodle: 0 axioms\n");
}

TEST_F(CheckRun, ProofsAreChecked) {
  auto source =
      SourceFile::from_string("prog.nodle", "lemma Bad(a: int, b: int):\n"
                                            "  such that (a <= b)\n"
                                            "  prove (b <= a) with proof\n"
                                            "    use Bad(b, a)\n");
  EXPECT_FALSE(run({"--check"}, {source}));
  EXPECT_TRUE(contains(err_.str(), "error: circular proof: Bad -> Bad\n"));
}

TEST_F(CheckRun, Z3ProofsAreCountedPerFile) {
  auto source =
      SourceFile::from_string("prog.nodle", "lemma SqGeSelf(n: int):\n"
                                            "  such that (n >= 1)\n"
                                            "  prove (n * n >= n) with proof\n"
                                            "    use z3()\n");
  EXPECT_TRUE(run({"--check"}, {source}));
  EXPECT_EQ(err_.str(), "prog.nodle: 0 axioms, 1 z3 proof\n");
}

TEST_F(CheckRun, TheWorkOfZ3IsBounded) {
  auto source =
      SourceFile::from_string("prog.nodle", "lemma SqGeSelf(n: int):\n"
                                            "  such that (n >= 1)\n"
                                            "  prove (n * n >= n) with proof\n"
                                            "    use z3()\n");
  EXPECT_FALSE(run({"--check", "--z3-rlimit", "1"}, {source}));
  EXPECT_TRUE(contains(err_.str(), "error: z3 gave up on Le(n, "));
}

TEST_F(CheckRun, AFailingCheckPrintsNoCpp) {
  EXPECT_FALSE(run({"--check", "-Ec"}, {recursive}));
  EXPECT_EQ(out_.str(), "");
}

TEST_F(CheckRun, APassingCheckPrintsTheCpp) {
  EXPECT_TRUE(run({"--check", "-Ec"}, {lib, prog}));
  EXPECT_TRUE(contains(out_.str(), "long long f(long long x)"));
}

TEST_F(CheckRun, WithoutCheckTheCppIsPrintedAsBefore) {
  EXPECT_TRUE(run({"-Ec"}, {recursive}));
  EXPECT_TRUE(contains(out_.str(), "long long f(long long x)"));
}

TEST_F(CheckRun, AllFilesMakeOneCppFile) {
  EXPECT_TRUE(run({"--check", "-Ec"}, {lib, prog}));
  const std::string out = out_.str();
  EXPECT_EQ(out.find("// Generated"), out.rfind("// Generated")) << out;
  EXPECT_TRUE(contains(out, "from lib.nodle, prog.nodle.")) << out;
}

TEST_F(CheckRun, WithoutCheckAllFilesMakeOneCppFileToo) {
  EXPECT_TRUE(run({"-Ec"}, {lib, prog}));
  const std::string out = out_.str();
  EXPECT_EQ(out.find("// Generated"), out.rfind("// Generated")) << out;
}

TEST_F(CheckRun, ACheckedProofParameterIsErased) {
  const SourceFile::Ptr proof = SourceFile::from_string(
      "proof.nodle", "lemma L35():\n"
                     "  prove (3 <= 5) with proof use z3()\n"
                     "def raw(x: int, h: x <= 5): int = x\n"
                     "def main(): int = raw(3, L35())\n");
  EXPECT_TRUE(run({"--check", "-Ec"}, {proof}));
  EXPECT_TRUE(contains(out_.str(), "return raw(3LL);")) << out_.str();
}
