#include "nodle/cli/pipeline.hpp"

#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"

namespace nodle::cli {

namespace {

/**
 * Lexes and parses `file`, calling the runners after each stage and stopping
 * at the first runner that returns false.
 *
 * @return the parsed program, or null if a runner stopped before parsing.
 */
std::unique_ptr<ast::Program> run_file(lexer::Lexer &lexer,
                                       const io::SourceFile::Ptr &file,
                                       const Runners &runners) {
  auto tokens = lexer.lex(file);
  for (const auto &runner : runners) {
    if (!runner->on_lexer(file, tokens)) {
      return nullptr;
    }
  }

  auto program = parser::Parser{}.parse(
      std::make_shared<parser::ParserContext>(std::move(tokens)));
  for (const auto &runner : runners) {
    if (!runner->on_parser(file, *program)) {
      break;
    }
  }
  return program;
}

} // namespace

bool run_pipeline(const std::vector<io::SourceFile::Ptr> &files,
                  const Runners &runners) {
  lexer::Lexer lexer;

  // Kept until the end so that runners may refer to earlier files' programs.
  std::vector<std::unique_ptr<ast::Program>> programs;
  for (const auto &file : files) {
    if (auto program = run_file(lexer, file, runners)) {
      programs.push_back(std::move(program));
    }
  }

  // Every runner finishes, even after an earlier one has failed.
  bool success = true;
  for (const auto &runner : runners) {
    success &= runner->on_finish();
  }
  return success;
}

} // namespace nodle::cli
