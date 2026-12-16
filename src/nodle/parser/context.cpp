#include "nodle/parser/context.hpp"

#include <string>

using namespace nodle::parser;

ParserContext::ParserContext(std::vector<nodle::lexer::Token> tokens)
    : tokens_(std::move(tokens)) {}

bool ParserContext::remaining() const { return offset < tokens_.size(); }

nodle::lexer::Token ParserContext::peek() const { return tokens_[offset]; }
void ParserContext::pop() { offset++; }

nodle::io::SyntaxError ParserContext::unexpected() const {
  if (remaining()) {
    lexer::Token token = peek();
    return {token.source_location(),
            "unexpected `" + std::string(token.text()) + "`"};
  }
  if (tokens_.empty()) {
    return {std::nullopt, "empty program"};
  }
  return {tokens_.back().source_location(), "unexpected end of file"};
}
