
// Generated from StreamDeclarationParser.g4 by ANTLR 4.12.0

#pragma once


#include "antlr4-runtime.h"




class  StreamDeclarationParser : public antlr4::Parser {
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

  enum {
    RuleParse = 0, RuleError = 1, RuleCore_stmt = 2, RuleCore_declaration = 3, 
    RuleStream_declaration = 4, RuleStream_update = 5, RuleEvent_list = 6, 
    RuleEvent_declaration = 7, RuleAttribute_dec_list = 8, RuleFilter_declaration_list = 9, 
    RuleAttribute_declaration = 10, RuleFilter_declaration = 11, RuleDatatype = 12, 
    RuleEvent_name = 13, RuleStream_name = 14, RuleAttribute_name = 15, 
    RuleFilter_name = 16, RuleAny_name = 17, RuleKeyword = 18
  };

  explicit StreamDeclarationParser(antlr4::TokenStream *input);

  StreamDeclarationParser(antlr4::TokenStream *input, const antlr4::atn::ParserATNSimulatorOptions &options);

  ~StreamDeclarationParser() override;

  std::string getGrammarFileName() const override;

  const antlr4::atn::ATN& getATN() const override;

  const std::vector<std::string>& getRuleNames() const override;

  const antlr4::dfa::Vocabulary& getVocabulary() const override;

  antlr4::atn::SerializedATNView getSerializedATN() const override;


  class ParseContext;
  class ErrorContext;
  class Core_stmtContext;
  class Core_declarationContext;
  class Stream_declarationContext;
  class Stream_updateContext;
  class Event_listContext;
  class Event_declarationContext;
  class Attribute_dec_listContext;
  class Filter_declaration_listContext;
  class Attribute_declarationContext;
  class Filter_declarationContext;
  class DatatypeContext;
  class Event_nameContext;
  class Stream_nameContext;
  class Attribute_nameContext;
  class Filter_nameContext;
  class Any_nameContext;
  class KeywordContext; 

  class  ParseContext : public antlr4::ParserRuleContext {
  public:
    ParseContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *EOF();
    std::vector<Core_stmtContext *> core_stmt();
    Core_stmtContext* core_stmt(size_t i);
    std::vector<ErrorContext *> error();
    ErrorContext* error(size_t i);


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  ParseContext* parse();

  class  ErrorContext : public antlr4::ParserRuleContext {
  public:
    antlr4::Token *unexpected_charToken = nullptr;
    ErrorContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *UNEXPECTED_CHAR();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  ErrorContext* error();

  class  Core_stmtContext : public antlr4::ParserRuleContext {
  public:
    Core_stmtContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Core_declarationContext *core_declaration();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Core_stmtContext* core_stmt();

  class  Core_declarationContext : public antlr4::ParserRuleContext {
  public:
    Core_declarationContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Stream_declarationContext *stream_declaration();
    Stream_updateContext *stream_update();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Core_declarationContext* core_declaration();

  class  Stream_declarationContext : public antlr4::ParserRuleContext {
  public:
    Stream_declarationContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *K_CREATE();
    antlr4::tree::TerminalNode *K_STREAM();
    Stream_nameContext *stream_name();
    antlr4::tree::TerminalNode *LEFT_CURLY_BRACKET();
    Event_listContext *event_list();
    antlr4::tree::TerminalNode *RIGHT_CURLY_BRACKET();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Stream_declarationContext* stream_declaration();

  class  Stream_updateContext : public antlr4::ParserRuleContext {
  public:
    Stream_updateContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *K_UPDATE();
    antlr4::tree::TerminalNode *K_STREAM();
    Stream_nameContext *stream_name();
    antlr4::tree::TerminalNode *K_EVENT();
    Event_nameContext *event_name();
    antlr4::tree::TerminalNode *K_ADD();
    antlr4::tree::TerminalNode *LEFT_CURLY_BRACKET();
    Filter_declaration_listContext *filter_declaration_list();
    antlr4::tree::TerminalNode *RIGHT_CURLY_BRACKET();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Stream_updateContext* stream_update();

  class  Event_listContext : public antlr4::ParserRuleContext {
  public:
    Event_listContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    std::vector<Event_declarationContext *> event_declaration();
    Event_declarationContext* event_declaration(size_t i);
    std::vector<antlr4::tree::TerminalNode *> COMMA();
    antlr4::tree::TerminalNode* COMMA(size_t i);


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Event_listContext* event_list();

  class  Event_declarationContext : public antlr4::ParserRuleContext {
  public:
    Event_declarationContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *K_EVENT();
    Event_nameContext *event_name();
    antlr4::tree::TerminalNode *LEFT_CURLY_BRACKET();
    Attribute_dec_listContext *attribute_dec_list();
    antlr4::tree::TerminalNode *RIGHT_CURLY_BRACKET();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Event_declarationContext* event_declaration();

  class  Attribute_dec_listContext : public antlr4::ParserRuleContext {
  public:
    Attribute_dec_listContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    std::vector<Attribute_declarationContext *> attribute_declaration();
    Attribute_declarationContext* attribute_declaration(size_t i);
    std::vector<antlr4::tree::TerminalNode *> COMMA();
    antlr4::tree::TerminalNode* COMMA(size_t i);


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Attribute_dec_listContext* attribute_dec_list();

  class  Filter_declaration_listContext : public antlr4::ParserRuleContext {
  public:
    Filter_declaration_listContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    std::vector<Filter_declarationContext *> filter_declaration();
    Filter_declarationContext* filter_declaration(size_t i);
    std::vector<antlr4::tree::TerminalNode *> COMMA();
    antlr4::tree::TerminalNode* COMMA(size_t i);


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Filter_declaration_listContext* filter_declaration_list();

  class  Attribute_declarationContext : public antlr4::ParserRuleContext {
  public:
    Attribute_declarationContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Attribute_nameContext *attribute_name();
    antlr4::tree::TerminalNode *COLON();
    DatatypeContext *datatype();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Attribute_declarationContext* attribute_declaration();

  class  Filter_declarationContext : public antlr4::ParserRuleContext {
  public:
    Filter_declarationContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Filter_nameContext *filter_name();
    antlr4::tree::TerminalNode *COLON();
    DatatypeContext *datatype();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Filter_declarationContext* filter_declaration();

  class  DatatypeContext : public antlr4::ParserRuleContext {
  public:
    DatatypeContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *INT();
    antlr4::tree::TerminalNode *STRING();
    antlr4::tree::TerminalNode *DOUBLE();
    antlr4::tree::TerminalNode *BOOLEAN();
    antlr4::tree::TerminalNode *PRIMARY_TIME();
    antlr4::tree::TerminalNode *IDENTIFIER();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  DatatypeContext* datatype();

  class  Event_nameContext : public antlr4::ParserRuleContext {
  public:
    Event_nameContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Any_nameContext *any_name();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Event_nameContext* event_name();

  class  Stream_nameContext : public antlr4::ParserRuleContext {
  public:
    Stream_nameContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Any_nameContext *any_name();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Stream_nameContext* stream_name();

  class  Attribute_nameContext : public antlr4::ParserRuleContext {
  public:
    Attribute_nameContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    Any_nameContext *any_name();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Attribute_nameContext* attribute_name();

  class  Filter_nameContext : public antlr4::ParserRuleContext {
  public:
    Filter_nameContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *FILTER_IDENTIFIER();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Filter_nameContext* filter_name();

  class  Any_nameContext : public antlr4::ParserRuleContext {
  public:
    Any_nameContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *IDENTIFIER();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  Any_nameContext* any_name();

  class  KeywordContext : public antlr4::ParserRuleContext {
  public:
    KeywordContext(antlr4::ParserRuleContext *parent, size_t invokingState);
    virtual size_t getRuleIndex() const override;
    antlr4::tree::TerminalNode *K_ALL();
    antlr4::tree::TerminalNode *K_AND();
    antlr4::tree::TerminalNode *K_ANY();
    antlr4::tree::TerminalNode *K_AS();
    antlr4::tree::TerminalNode *K_BY();
    antlr4::tree::TerminalNode *K_CONSUME();
    antlr4::tree::TerminalNode *K_CREATE();
    antlr4::tree::TerminalNode *K_DISTINCT();
    antlr4::tree::TerminalNode *K_EVENT();
    antlr4::tree::TerminalNode *K_EVENTS();
    antlr4::tree::TerminalNode *K_FILTER();
    antlr4::tree::TerminalNode *K_FROM();
    antlr4::tree::TerminalNode *K_HOURS();
    antlr4::tree::TerminalNode *K_IN();
    antlr4::tree::TerminalNode *K_LAST();
    antlr4::tree::TerminalNode *K_LIKE();
    antlr4::tree::TerminalNode *K_MAX();
    antlr4::tree::TerminalNode *K_MINUTES();
    antlr4::tree::TerminalNode *K_NEXT();
    antlr4::tree::TerminalNode *K_NONE();
    antlr4::tree::TerminalNode *K_NOT();
    antlr4::tree::TerminalNode *K_OR();
    antlr4::tree::TerminalNode *K_PARTITION();
    antlr4::tree::TerminalNode *K_SECONDS();
    antlr4::tree::TerminalNode *K_SELECT();
    antlr4::tree::TerminalNode *K_STREAM();
    antlr4::tree::TerminalNode *K_STRICT();
    antlr4::tree::TerminalNode *K_UNLESS();
    antlr4::tree::TerminalNode *K_WHERE();
    antlr4::tree::TerminalNode *K_WITHIN();


    virtual std::any accept(antlr4::tree::ParseTreeVisitor *visitor) override;
   
  };

  KeywordContext* keyword();


  // By default the static state used to implement the parser is lazily initialized during the first
  // call to the constructor. You can call this function if you wish to initialize the static state
  // ahead of time.
  static void initialize();

private:
};

