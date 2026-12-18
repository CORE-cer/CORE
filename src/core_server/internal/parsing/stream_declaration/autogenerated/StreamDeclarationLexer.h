
// Generated from StreamDeclarationLexer.g4 by ANTLR 4.12.0

#pragma once


#include "antlr4-runtime.h"




class  StreamDeclarationLexer : public antlr4::Lexer {
public:
  enum {
    K_ALL = 1, K_AND = 2, K_ANY = 3, K_AS = 4, K_BY = 5, K_CONSUME = 6, 
    K_CREATE = 7, K_DISTINCT = 8, K_EVENT = 9, K_EVENTS = 10, K_FILTER = 11, 
    K_FROM = 12, K_HOURS = 13, K_IN = 14, K_LAST = 15, K_LIKE = 16, K_MAX = 17, 
    K_MINUTES = 18, K_NEXT = 19, K_NONE = 20, K_NOT = 21, K_OR = 22, K_PARTITION = 23, 
    K_SECONDS = 24, K_SELECT = 25, K_STREAM = 26, K_STRICT = 27, K_UNLESS = 28, 
    K_WHERE = 29, K_WITHIN = 30, K_UPDATE = 31, K_ADD = 32, PERCENT = 33, 
    PLUS = 34, MINUS = 35, STAR = 36, SLASH = 37, LE = 38, LEQ = 39, GE = 40, 
    GEQ = 41, EQ = 42, NEQ = 43, INT = 44, STRING = 45, DOUBLE = 46, LONG = 47, 
    BOOLEAN = 48, PRIMARY_TIME = 49, SEMICOLON = 50, COMMA = 51, DOUBLE_DOT = 52, 
    LEFT_PARENTHESIS = 53, RIGHT_PARENTHESIS = 54, LEFT_SQUARE_BRACKET = 55, 
    RIGHT_SQUARE_BRACKET = 56, LEFT_CURLY_BRACKET = 57, RIGHT_CURLY_BRACKET = 58, 
    COLON = 59, IDENTIFIER = 60, FILTER_IDENTIFIER = 61, FLOAT_LITERAL = 62, 
    INTEGER_LITERAL = 63, NUMERICAL_EXPONENT = 64, STRING_LITERAL = 65, 
    REGEXP = 66, SINGLE_LINE_COMMENT = 67, MULTILINE_COMMENT = 68, SPACES = 69, 
    UNEXPECTED_CHAR = 70
  };

  explicit StreamDeclarationLexer(antlr4::CharStream *input);

  ~StreamDeclarationLexer() override;


  std::string getGrammarFileName() const override;

  const std::vector<std::string>& getRuleNames() const override;

  const std::vector<std::string>& getChannelNames() const override;

  const std::vector<std::string>& getModeNames() const override;

  const antlr4::dfa::Vocabulary& getVocabulary() const override;

  antlr4::atn::SerializedATNView getSerializedATN() const override;

  const antlr4::atn::ATN& getATN() const override;

  // By default the static state used to implement the lexer is lazily initialized during the first
  // call to the constructor. You can call this function if you wish to initialize the static state
  // ahead of time.
  static void initialize();

private:

  // Individual action functions triggered by action() above.

  // Individual semantic predicate functions triggered by sempred() above.

};

