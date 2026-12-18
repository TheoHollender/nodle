#include "nodle/cli/pipeline.hpp"

#include "nodle/io/syntax_error.hpp"
#include "nodle/lexer/lexer.hpp"
#include "nodle/parser/parser.hpp"
#include "nodle/types/diagnostic.hpp"

namespace nodle::cli {

namespace {

void report(const io::SyntaxError &err, const io::SourceFile &file,
            std::ostream &out) {
  if (err.location.has_value()) {
    out << types::to_string(
        {types::Severity::Error, *err.location, err.what()});
  } else {
    out << "error: " << err.what() << "\n    -------> " << file.path().string()
        << "\n";
  }
}

// Returns null if a runner stopped early or the file doesn't parse.
std::unique_ptr<ast::Program> run_file(lexer::Lexer &lexer,
                                       const io::SourceFile::Ptr &file,
                                       const Runners &runners,
                                       std::ostream &err, bool &syntax_error) {
  std::unique_ptr<ast::Program> program;
  try {
    auto tokens = lexer.lex(file);
    for (const auto &runner : runners) {
      if (!runner->on_lexer(file, tokens)) {
        return nullptr;
      }
    }
    program = parser::Parser{}.parse(
        std::make_shared<parser::ParserContext>(std::move(tokens)));
  } catch (const io::SyntaxError &error) {
    report(error, *file, err);
    syntax_error = true;
    return nullptr;
  }

  for (const auto &runner : runners) {
    if (!runner->on_parser(file, *program)) {
      break;
    }
  }
  return program;
}

} // namespace

bool run_pipeline(const std::vector<io::SourceFile::Ptr> &files,
                  const Runners &runners, std::ostream &err) {
  lexer::Lexer lexer;

  std::vector<std::unique_ptr<ast::Program>> programs;
  bool syntax_error = false;
  for (const auto &file : files) {
    if (auto program = run_file(lexer, file, runners, err, syntax_error)) {
      programs.push_back(std::move(program));
    }
  }
  if (syntax_error) {
    return false;
  }

  bool success = true;
  for (const auto &runner : runners) {
    success &= runner->on_finish();
  }
  return success;
}

} // namespace nodle::cli
