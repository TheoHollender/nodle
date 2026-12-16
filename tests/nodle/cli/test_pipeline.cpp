#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "nodle/ast/ast.hpp"
#include "nodle/cli/pipeline.hpp"
#include "nodle/cli/runner.hpp"
#include "nodle/io/file.hpp"

using nodle::ast::Program;
using nodle::cli::run_pipeline;
using nodle::cli::RunnerCLI;
using nodle::cli::Runners;
using nodle::io::SourceFile;

namespace {

using Log = std::vector<std::string>;

// Logs each call as "<name> <hook> <file>" and returns the configured result.
struct RecordingRunner : public RunnerCLI {
  RecordingRunner(std::string name, Log &log)
      : name(std::move(name)), log(log) {}

  std::string name;
  Log &log;
  bool lexer_result = true;
  bool parser_result = true;
  bool finish_result = true;

  bool on_lexer(const SourceFile::Ptr &file,
                const nodle::lexer::Tokens &) override {
    log.push_back(name + " lexer " + file->path().string());
    return lexer_result;
  }

  bool on_parser(const SourceFile::Ptr &file, const Program &) override {
    log.push_back(name + " parser " + file->path().string());
    return parser_result;
  }

  bool on_finish() override {
    log.push_back(name + " finish");
    return finish_result;
  }
};

// Keeps every program it is given and reads them only in `on_finish`.
struct ProgramKeeper : public RunnerCLI {
  std::vector<const Program *> programs;
  std::vector<std::string> function_names;

  bool on_parser(const SourceFile::Ptr &, const Program &program) override {
    programs.push_back(&program);
    return true;
  }

  bool on_finish() override {
    for (const Program *program : programs) {
      const auto &decl = *program->decls.at(0);
      function_names.push_back(
          dynamic_cast<const nodle::ast::FunctionDecl &>(decl).fn.name);
    }
    return true;
  }
};

const std::vector<SourceFile::Ptr> files = {
    SourceFile::from_string("a", "def f(): int = 1\n"),
    SourceFile::from_string("b", "def g(): int = 2\n")};

// Two recording runners, named A and B, sharing one log.
class PipelineTest : public ::testing::Test {
protected:
  Log log;
  std::shared_ptr<RecordingRunner> a =
      std::make_shared<RecordingRunner>("A", log);
  std::shared_ptr<RecordingRunner> b =
      std::make_shared<RecordingRunner>("B", log);

  bool run() { return run_pipeline(files, Runners{a, b}); }
};

} // namespace

TEST_F(PipelineTest, CallsEachRunnerForEachStageThenFinishes) {
  EXPECT_TRUE(run());

  EXPECT_EQ(log, (Log{
                     "A lexer a",
                     "B lexer a",
                     "A parser a",
                     "B parser a",
                     "A lexer b",
                     "B lexer b",
                     "A parser b",
                     "B parser b",
                     "A finish",
                     "B finish",
                 }));
}

TEST_F(PipelineTest, FalseFromLexerSkipsLaterRunnersAndParsing) {
  a->lexer_result = false;

  EXPECT_TRUE(run());

  EXPECT_EQ(log, (Log{
                     "A lexer a",
                     "A lexer b",
                     "A finish",
                     "B finish",
                 }));
}

TEST_F(PipelineTest, FalseFromParserSkipsLaterRunnersButNotLaterFiles) {
  a->parser_result = false;

  EXPECT_TRUE(run());

  EXPECT_EQ(log, (Log{
                     "A lexer a",
                     "B lexer a",
                     "A parser a",
                     "A lexer b",
                     "B lexer b",
                     "A parser b",
                     "A finish",
                     "B finish",
                 }));
}

TEST_F(PipelineTest, FailsWhenAnyFinishFailsButStillFinishesEveryRunner) {
  a->finish_result = false;

  EXPECT_FALSE(run());

  EXPECT_EQ(Log(log.end() - 2, log.end()), (Log{"A finish", "B finish"}));
}

TEST(Pipeline, ProgramsOfAllFilesStayAliveUntilFinish) {
  auto keeper = std::make_shared<ProgramKeeper>();

  EXPECT_TRUE(run_pipeline(files, Runners{keeper}));

  EXPECT_EQ(keeper->function_names, (std::vector<std::string>{"f", "g"}));
}

TEST(Pipeline, ASyntaxErrorIsReportedAtItsTokenAndStopsBeforeFinish) {
  Log log;
  auto runner = std::make_shared<RecordingRunner>("A", log);
  std::ostringstream err;
  std::vector<SourceFile::Ptr> sources = {
      SourceFile::from_string("bad", "def f(): int = 1 )\n"), files[1]};

  EXPECT_FALSE(run_pipeline(sources, Runners{runner}, err));

  // The other file still goes through every stage, so that all the syntax
  // errors are reported; nothing finishes.
  EXPECT_EQ(log, (Log{"A lexer bad", "A lexer b", "A parser b"}));
  EXPECT_EQ(err.str().rfind("error: unexpected `)`\n", 0), 0u) << err.str();
  EXPECT_NE(err.str().find("bad:1:18"), std::string::npos) << err.str();
}

TEST(Pipeline, AnUnknownCharacterIsReportedAtIt) {
  std::ostringstream err;

  EXPECT_FALSE(
      run_pipeline({SourceFile::from_string("bad", "def f@")}, Runners{}, err));

  EXPECT_EQ(err.str().rfind("error: unexpected character `@`\n", 0), 0u)
      << err.str();
  EXPECT_NE(err.str().find("bad:1:6"), std::string::npos) << err.str();
}

TEST(Pipeline, AMissingEndIsReportedAtTheLastToken) {
  std::ostringstream err;

  EXPECT_FALSE(run_pipeline({SourceFile::from_string("bad", "def f(): int =")},
                            Runners{}, err));

  EXPECT_EQ(err.str().rfind("error: unexpected end of file\n", 0), 0u)
      << err.str();
  EXPECT_NE(err.str().find("bad:1:14"), std::string::npos) << err.str();
}

TEST(Pipeline, AnEmptyFileIsReportedWithItsPath) {
  std::ostringstream err;

  EXPECT_FALSE(
      run_pipeline({SourceFile::from_string("empty", "\n")}, Runners{}, err));

  EXPECT_EQ(err.str(), "error: empty program\n    -------> empty\n");
}
