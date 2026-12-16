#pragma once

#include "nodle/io/syntax_error.hpp"
#include "nodle/lexer/token.hpp"
#include <memory>

namespace nodle::parser {

struct ParserContext {
private:
  std::vector<lexer::Token> tokens_;
  uint32_t offset = 0;

public:
  ParserContext(std::vector<lexer::Token> tokens);

  bool remaining() const;

  lexer::Token peek() const;
  void pop();

  /**
   * The error for a program that cannot go on at the current token:
   * "unexpected `tok`" at that token, or "unexpected end of file" at the last
   * token if there is none left.
   */
  io::SyntaxError unexpected() const;
};

using ParserContextPtr = std::shared_ptr<ParserContext>;

} // namespace nodle::parser
