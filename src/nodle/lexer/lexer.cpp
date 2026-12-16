
#include "nodle/lexer/lexer.hpp"

#include <string>

#include "nodle/io/syntax_error.hpp"

using namespace nodle::lexer;

Lexer::Lexer() : rules_(rules::create_all_rules()) {}
Lexer::Lexer(std::vector<rules::LexerRule> rules) : rules_(std::move(rules)) {}

std::pair<Token, bool> Lexer::lex_token(nodle::io::SourceLocation location) {
  uint32_t max_length = 0;
  rules::LexerResult best_result{};
  for (const rules::LexerRule &rule : rules_) {
    auto opt_result = rule(location);

    if (!opt_result.has_value()) {
      continue;
    }

    auto result = opt_result.value();
    if (result.length <= max_length) {
      continue;
    }

    max_length = result.length;
    best_result = result;
  }

  if (max_length == 0) {
    nodle::io::SourceLocation character(location.file(), location.offset(), 1);
    throw nodle::io::SyntaxError(character, "unexpected character `" +
                                                std::string(character.text()) +
                                                "`");
  }

  Token token(best_result.type,
              nodle::io::SourceLocation(location.file(), location.offset(),
                                        max_length));
  return {std::move(token), best_result.should_skip};
}
std::vector<Token> Lexer::lex(nodle::io::SourceFile::Ptr file) {
  uint32_t offset = 0;
  std::string_view content = file->content();

  std::vector<Token> tokens;

  while (offset < content.size()) {
    if (std::isspace(content[offset])) {
      offset++;
      continue;
    }

    auto [token, should_skip] = lex_token(nodle::io::SourceLocation(
        file, offset, static_cast<uint32_t>(content.size() - offset)));

    offset += token.source_location().length();
    if (!should_skip) {
      tokens.push_back(std::move(token));
    }
  }

  return tokens;
}
