
// Generated from StreamDeclarationParser.g4 by ANTLR 4.12.0


#include "StreamDeclarationParserVisitor.h"

#include "StreamDeclarationParser.h"


using namespace antlrcpp;

using namespace antlr4;

namespace {

struct StreamDeclarationParserStaticData final {
  StreamDeclarationParserStaticData(std::vector<std::string> ruleNames,
                        std::vector<std::string> literalNames,
                        std::vector<std::string> symbolicNames)
      : ruleNames(std::move(ruleNames)), literalNames(std::move(literalNames)),
        symbolicNames(std::move(symbolicNames)),
        vocabulary(this->literalNames, this->symbolicNames) {}

  StreamDeclarationParserStaticData(const StreamDeclarationParserStaticData&) = delete;
  StreamDeclarationParserStaticData(StreamDeclarationParserStaticData&&) = delete;
  StreamDeclarationParserStaticData& operator=(const StreamDeclarationParserStaticData&) = delete;
  StreamDeclarationParserStaticData& operator=(StreamDeclarationParserStaticData&&) = delete;

  std::vector<antlr4::dfa::DFA> decisionToDFA;
  antlr4::atn::PredictionContextCache sharedContextCache;
  const std::vector<std::string> ruleNames;
  const std::vector<std::string> literalNames;
  const std::vector<std::string> symbolicNames;
  const antlr4::dfa::Vocabulary vocabulary;
  antlr4::atn::SerializedATNView serializedATN;
  std::unique_ptr<antlr4::atn::ATN> atn;
};

::antlr4::internal::OnceFlag streamdeclarationparserParserOnceFlag;
StreamDeclarationParserStaticData *streamdeclarationparserParserStaticData = nullptr;

void streamdeclarationparserParserInitialize() {
  assert(streamdeclarationparserParserStaticData == nullptr);
  auto staticData = std::make_unique<StreamDeclarationParserStaticData>(
    std::vector<std::string>{
      "parse", "error", "core_stmt", "core_declaration", "stream_declaration", 
      "stream_update", "event_list", "event_declaration", "attribute_dec_list", 
      "filter_declaration_list", "attribute_declaration", "filter_declaration", 
      "datatype", "event_name", "stream_name", "attribute_name", "filter_name", 
      "any_name", "keyword"
    },
    std::vector<std::string>{
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", 
      "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "'%'", 
      "'+'", "'-'", "'*'", "'/'", "'<'", "'<='", "'>'", "'>='", "", "", 
      "'int'", "'string'", "'double'", "'long'", "'boolean'", "'primary_time'", 
      "';'", "','", "'..'", "'('", "')'", "'['", "']'", "'{'", "'}'", "':'"
    },
    std::vector<std::string>{
      "", "K_ALL", "K_AND", "K_ANY", "K_AS", "K_BY", "K_CONSUME", "K_CREATE", 
      "K_DISTINCT", "K_EVENT", "K_EVENTS", "K_FILTER", "K_FROM", "K_HOURS", 
      "K_IN", "K_LAST", "K_LIKE", "K_MAX", "K_MINUTES", "K_NEXT", "K_NONE", 
      "K_NOT", "K_OR", "K_PARTITION", "K_SECONDS", "K_SELECT", "K_STREAM", 
      "K_STRICT", "K_UNLESS", "K_WHERE", "K_WITHIN", "K_UPDATE", "K_ADD", 
      "PERCENT", "PLUS", "MINUS", "STAR", "SLASH", "LE", "LEQ", "GE", "GEQ", 
      "EQ", "NEQ", "INT", "STRING", "DOUBLE", "LONG", "BOOLEAN", "PRIMARY_TIME", 
      "SEMICOLON", "COMMA", "DOUBLE_DOT", "LEFT_PARENTHESIS", "RIGHT_PARENTHESIS", 
      "LEFT_SQUARE_BRACKET", "RIGHT_SQUARE_BRACKET", "LEFT_CURLY_BRACKET", 
      "RIGHT_CURLY_BRACKET", "COLON", "IDENTIFIER", "FILTER_IDENTIFIER", 
      "FLOAT_LITERAL", "INTEGER_LITERAL", "NUMERICAL_EXPONENT", "STRING_LITERAL", 
      "REGEXP", "SINGLE_LINE_COMMENT", "MULTILINE_COMMENT", "SPACES", "UNEXPECTED_CHAR"
    }
  );
  static const int32_t serializedATNSegment[] = {
  	4,1,70,129,2,0,7,0,2,1,7,1,2,2,7,2,2,3,7,3,2,4,7,4,2,5,7,5,2,6,7,6,2,
  	7,7,7,2,8,7,8,2,9,7,9,2,10,7,10,2,11,7,11,2,12,7,12,2,13,7,13,2,14,7,
  	14,2,15,7,15,2,16,7,16,2,17,7,17,2,18,7,18,1,0,1,0,5,0,41,8,0,10,0,12,
  	0,44,9,0,1,0,1,0,1,1,1,1,1,1,1,2,1,2,1,3,1,3,3,3,55,8,3,1,4,1,4,1,4,1,
  	4,1,4,1,4,1,4,1,5,1,5,1,5,1,5,1,5,1,5,1,5,1,5,1,5,1,5,1,6,1,6,1,6,5,6,
  	77,8,6,10,6,12,6,80,9,6,1,7,1,7,1,7,1,7,1,7,1,7,1,8,1,8,1,8,1,8,5,8,92,
  	8,8,10,8,12,8,95,9,8,3,8,97,8,8,1,9,1,9,1,9,5,9,102,8,9,10,9,12,9,105,
  	9,9,1,10,1,10,1,10,1,10,1,11,1,11,1,11,1,11,1,12,1,12,1,13,1,13,1,14,
  	1,14,1,15,1,15,1,16,1,16,1,17,1,17,1,18,1,18,1,18,0,0,19,0,2,4,6,8,10,
  	12,14,16,18,20,22,24,26,28,30,32,34,36,0,2,3,0,44,46,48,49,60,60,1,0,
  	1,30,116,0,42,1,0,0,0,2,47,1,0,0,0,4,50,1,0,0,0,6,54,1,0,0,0,8,56,1,0,
  	0,0,10,63,1,0,0,0,12,73,1,0,0,0,14,81,1,0,0,0,16,96,1,0,0,0,18,98,1,0,
  	0,0,20,106,1,0,0,0,22,110,1,0,0,0,24,114,1,0,0,0,26,116,1,0,0,0,28,118,
  	1,0,0,0,30,120,1,0,0,0,32,122,1,0,0,0,34,124,1,0,0,0,36,126,1,0,0,0,38,
  	41,3,4,2,0,39,41,3,2,1,0,40,38,1,0,0,0,40,39,1,0,0,0,41,44,1,0,0,0,42,
  	40,1,0,0,0,42,43,1,0,0,0,43,45,1,0,0,0,44,42,1,0,0,0,45,46,5,0,0,1,46,
  	1,1,0,0,0,47,48,5,70,0,0,48,49,6,1,-1,0,49,3,1,0,0,0,50,51,3,6,3,0,51,
  	5,1,0,0,0,52,55,3,8,4,0,53,55,3,10,5,0,54,52,1,0,0,0,54,53,1,0,0,0,55,
  	7,1,0,0,0,56,57,5,7,0,0,57,58,5,26,0,0,58,59,3,28,14,0,59,60,5,57,0,0,
  	60,61,3,12,6,0,61,62,5,58,0,0,62,9,1,0,0,0,63,64,5,31,0,0,64,65,5,26,
  	0,0,65,66,3,28,14,0,66,67,5,9,0,0,67,68,3,26,13,0,68,69,5,32,0,0,69,70,
  	5,57,0,0,70,71,3,18,9,0,71,72,5,58,0,0,72,11,1,0,0,0,73,78,3,14,7,0,74,
  	75,5,51,0,0,75,77,3,14,7,0,76,74,1,0,0,0,77,80,1,0,0,0,78,76,1,0,0,0,
  	78,79,1,0,0,0,79,13,1,0,0,0,80,78,1,0,0,0,81,82,5,9,0,0,82,83,3,26,13,
  	0,83,84,5,57,0,0,84,85,3,16,8,0,85,86,5,58,0,0,86,15,1,0,0,0,87,97,1,
  	0,0,0,88,93,3,20,10,0,89,90,5,51,0,0,90,92,3,20,10,0,91,89,1,0,0,0,92,
  	95,1,0,0,0,93,91,1,0,0,0,93,94,1,0,0,0,94,97,1,0,0,0,95,93,1,0,0,0,96,
  	87,1,0,0,0,96,88,1,0,0,0,97,17,1,0,0,0,98,103,3,22,11,0,99,100,5,51,0,
  	0,100,102,3,22,11,0,101,99,1,0,0,0,102,105,1,0,0,0,103,101,1,0,0,0,103,
  	104,1,0,0,0,104,19,1,0,0,0,105,103,1,0,0,0,106,107,3,30,15,0,107,108,
  	5,59,0,0,108,109,3,24,12,0,109,21,1,0,0,0,110,111,3,32,16,0,111,112,5,
  	59,0,0,112,113,3,24,12,0,113,23,1,0,0,0,114,115,7,0,0,0,115,25,1,0,0,
  	0,116,117,3,34,17,0,117,27,1,0,0,0,118,119,3,34,17,0,119,29,1,0,0,0,120,
  	121,3,34,17,0,121,31,1,0,0,0,122,123,5,61,0,0,123,33,1,0,0,0,124,125,
  	5,60,0,0,125,35,1,0,0,0,126,127,7,1,0,0,127,37,1,0,0,0,7,40,42,54,78,
  	93,96,103
  };
  staticData->serializedATN = antlr4::atn::SerializedATNView(serializedATNSegment, sizeof(serializedATNSegment) / sizeof(serializedATNSegment[0]));

  antlr4::atn::ATNDeserializer deserializer;
  staticData->atn = deserializer.deserialize(staticData->serializedATN);

  const size_t count = staticData->atn->getNumberOfDecisions();
  staticData->decisionToDFA.reserve(count);
  for (size_t i = 0; i < count; i++) { 
    staticData->decisionToDFA.emplace_back(staticData->atn->getDecisionState(i), i);
  }
  streamdeclarationparserParserStaticData = staticData.release();
}

}

StreamDeclarationParser::StreamDeclarationParser(TokenStream *input) : StreamDeclarationParser(input, antlr4::atn::ParserATNSimulatorOptions()) {}

StreamDeclarationParser::StreamDeclarationParser(TokenStream *input, const antlr4::atn::ParserATNSimulatorOptions &options) : Parser(input) {
  StreamDeclarationParser::initialize();
  _interpreter = new atn::ParserATNSimulator(this, *streamdeclarationparserParserStaticData->atn, streamdeclarationparserParserStaticData->decisionToDFA, streamdeclarationparserParserStaticData->sharedContextCache, options);
}

StreamDeclarationParser::~StreamDeclarationParser() {
  delete _interpreter;
}

const atn::ATN& StreamDeclarationParser::getATN() const {
  return *streamdeclarationparserParserStaticData->atn;
}

std::string StreamDeclarationParser::getGrammarFileName() const {
  return "StreamDeclarationParser.g4";
}

const std::vector<std::string>& StreamDeclarationParser::getRuleNames() const {
  return streamdeclarationparserParserStaticData->ruleNames;
}

const dfa::Vocabulary& StreamDeclarationParser::getVocabulary() const {
  return streamdeclarationparserParserStaticData->vocabulary;
}

antlr4::atn::SerializedATNView StreamDeclarationParser::getSerializedATN() const {
  return streamdeclarationparserParserStaticData->serializedATN;
}


//----------------- ParseContext ------------------------------------------------------------------

StreamDeclarationParser::ParseContext::ParseContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::ParseContext::EOF() {
  return getToken(StreamDeclarationParser::EOF, 0);
}

std::vector<StreamDeclarationParser::Core_stmtContext *> StreamDeclarationParser::ParseContext::core_stmt() {
  return getRuleContexts<StreamDeclarationParser::Core_stmtContext>();
}

StreamDeclarationParser::Core_stmtContext* StreamDeclarationParser::ParseContext::core_stmt(size_t i) {
  return getRuleContext<StreamDeclarationParser::Core_stmtContext>(i);
}

std::vector<StreamDeclarationParser::ErrorContext *> StreamDeclarationParser::ParseContext::error() {
  return getRuleContexts<StreamDeclarationParser::ErrorContext>();
}

StreamDeclarationParser::ErrorContext* StreamDeclarationParser::ParseContext::error(size_t i) {
  return getRuleContext<StreamDeclarationParser::ErrorContext>(i);
}


size_t StreamDeclarationParser::ParseContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleParse;
}


std::any StreamDeclarationParser::ParseContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitParse(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::ParseContext* StreamDeclarationParser::parse() {
  ParseContext *_localctx = _tracker.createInstance<ParseContext>(_ctx, getState());
  enterRule(_localctx, 0, StreamDeclarationParser::RuleParse);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(42);
    _errHandler->sync(this);
    _la = _input->LA(1);
    while (((((_la - 7) & ~ 0x3fULL) == 0) &&
      ((1ULL << (_la - 7)) & -9223372036837998591) != 0)) {
      setState(40);
      _errHandler->sync(this);
      switch (_input->LA(1)) {
        case StreamDeclarationParser::K_CREATE:
        case StreamDeclarationParser::K_UPDATE: {
          setState(38);
          core_stmt();
          break;
        }

        case StreamDeclarationParser::UNEXPECTED_CHAR: {
          setState(39);
          error();
          break;
        }

      default:
        throw NoViableAltException(this);
      }
      setState(44);
      _errHandler->sync(this);
      _la = _input->LA(1);
    }
    setState(45);
    match(StreamDeclarationParser::EOF);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- ErrorContext ------------------------------------------------------------------

StreamDeclarationParser::ErrorContext::ErrorContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::ErrorContext::UNEXPECTED_CHAR() {
  return getToken(StreamDeclarationParser::UNEXPECTED_CHAR, 0);
}


size_t StreamDeclarationParser::ErrorContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleError;
}


std::any StreamDeclarationParser::ErrorContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitError(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::ErrorContext* StreamDeclarationParser::error() {
  ErrorContext *_localctx = _tracker.createInstance<ErrorContext>(_ctx, getState());
  enterRule(_localctx, 2, StreamDeclarationParser::RuleError);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(47);
    antlrcpp::downCast<ErrorContext *>(_localctx)->unexpected_charToken = match(StreamDeclarationParser::UNEXPECTED_CHAR);

         throw new RuntimeException("UNEXPECTED_CHAR=" + (antlrcpp::downCast<ErrorContext *>(_localctx)->unexpected_charToken != nullptr ? antlrcpp::downCast<ErrorContext *>(_localctx)->unexpected_charToken->getText() : ""));
       
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Core_stmtContext ------------------------------------------------------------------

StreamDeclarationParser::Core_stmtContext::Core_stmtContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Core_declarationContext* StreamDeclarationParser::Core_stmtContext::core_declaration() {
  return getRuleContext<StreamDeclarationParser::Core_declarationContext>(0);
}


size_t StreamDeclarationParser::Core_stmtContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleCore_stmt;
}


std::any StreamDeclarationParser::Core_stmtContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitCore_stmt(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Core_stmtContext* StreamDeclarationParser::core_stmt() {
  Core_stmtContext *_localctx = _tracker.createInstance<Core_stmtContext>(_ctx, getState());
  enterRule(_localctx, 4, StreamDeclarationParser::RuleCore_stmt);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(50);
    core_declaration();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Core_declarationContext ------------------------------------------------------------------

StreamDeclarationParser::Core_declarationContext::Core_declarationContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Stream_declarationContext* StreamDeclarationParser::Core_declarationContext::stream_declaration() {
  return getRuleContext<StreamDeclarationParser::Stream_declarationContext>(0);
}

StreamDeclarationParser::Stream_updateContext* StreamDeclarationParser::Core_declarationContext::stream_update() {
  return getRuleContext<StreamDeclarationParser::Stream_updateContext>(0);
}


size_t StreamDeclarationParser::Core_declarationContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleCore_declaration;
}


std::any StreamDeclarationParser::Core_declarationContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitCore_declaration(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Core_declarationContext* StreamDeclarationParser::core_declaration() {
  Core_declarationContext *_localctx = _tracker.createInstance<Core_declarationContext>(_ctx, getState());
  enterRule(_localctx, 6, StreamDeclarationParser::RuleCore_declaration);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    setState(54);
    _errHandler->sync(this);
    switch (_input->LA(1)) {
      case StreamDeclarationParser::K_CREATE: {
        enterOuterAlt(_localctx, 1);
        setState(52);
        stream_declaration();
        break;
      }

      case StreamDeclarationParser::K_UPDATE: {
        enterOuterAlt(_localctx, 2);
        setState(53);
        stream_update();
        break;
      }

    default:
      throw NoViableAltException(this);
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Stream_declarationContext ------------------------------------------------------------------

StreamDeclarationParser::Stream_declarationContext::Stream_declarationContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::Stream_declarationContext::K_CREATE() {
  return getToken(StreamDeclarationParser::K_CREATE, 0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_declarationContext::K_STREAM() {
  return getToken(StreamDeclarationParser::K_STREAM, 0);
}

StreamDeclarationParser::Stream_nameContext* StreamDeclarationParser::Stream_declarationContext::stream_name() {
  return getRuleContext<StreamDeclarationParser::Stream_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_declarationContext::LEFT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::LEFT_CURLY_BRACKET, 0);
}

StreamDeclarationParser::Event_listContext* StreamDeclarationParser::Stream_declarationContext::event_list() {
  return getRuleContext<StreamDeclarationParser::Event_listContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_declarationContext::RIGHT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::RIGHT_CURLY_BRACKET, 0);
}


size_t StreamDeclarationParser::Stream_declarationContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleStream_declaration;
}


std::any StreamDeclarationParser::Stream_declarationContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitStream_declaration(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Stream_declarationContext* StreamDeclarationParser::stream_declaration() {
  Stream_declarationContext *_localctx = _tracker.createInstance<Stream_declarationContext>(_ctx, getState());
  enterRule(_localctx, 8, StreamDeclarationParser::RuleStream_declaration);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(56);
    match(StreamDeclarationParser::K_CREATE);
    setState(57);
    match(StreamDeclarationParser::K_STREAM);
    setState(58);
    stream_name();
    setState(59);
    match(StreamDeclarationParser::LEFT_CURLY_BRACKET);
    setState(60);
    event_list();
    setState(61);
    match(StreamDeclarationParser::RIGHT_CURLY_BRACKET);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Stream_updateContext ------------------------------------------------------------------

StreamDeclarationParser::Stream_updateContext::Stream_updateContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::K_UPDATE() {
  return getToken(StreamDeclarationParser::K_UPDATE, 0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::K_STREAM() {
  return getToken(StreamDeclarationParser::K_STREAM, 0);
}

StreamDeclarationParser::Stream_nameContext* StreamDeclarationParser::Stream_updateContext::stream_name() {
  return getRuleContext<StreamDeclarationParser::Stream_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::K_EVENT() {
  return getToken(StreamDeclarationParser::K_EVENT, 0);
}

StreamDeclarationParser::Event_nameContext* StreamDeclarationParser::Stream_updateContext::event_name() {
  return getRuleContext<StreamDeclarationParser::Event_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::K_ADD() {
  return getToken(StreamDeclarationParser::K_ADD, 0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::LEFT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::LEFT_CURLY_BRACKET, 0);
}

StreamDeclarationParser::Filter_declaration_listContext* StreamDeclarationParser::Stream_updateContext::filter_declaration_list() {
  return getRuleContext<StreamDeclarationParser::Filter_declaration_listContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Stream_updateContext::RIGHT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::RIGHT_CURLY_BRACKET, 0);
}


size_t StreamDeclarationParser::Stream_updateContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleStream_update;
}


std::any StreamDeclarationParser::Stream_updateContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitStream_update(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Stream_updateContext* StreamDeclarationParser::stream_update() {
  Stream_updateContext *_localctx = _tracker.createInstance<Stream_updateContext>(_ctx, getState());
  enterRule(_localctx, 10, StreamDeclarationParser::RuleStream_update);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(63);
    match(StreamDeclarationParser::K_UPDATE);
    setState(64);
    match(StreamDeclarationParser::K_STREAM);
    setState(65);
    stream_name();
    setState(66);
    match(StreamDeclarationParser::K_EVENT);
    setState(67);
    event_name();
    setState(68);
    match(StreamDeclarationParser::K_ADD);
    setState(69);
    match(StreamDeclarationParser::LEFT_CURLY_BRACKET);
    setState(70);
    filter_declaration_list();
    setState(71);
    match(StreamDeclarationParser::RIGHT_CURLY_BRACKET);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Event_listContext ------------------------------------------------------------------

StreamDeclarationParser::Event_listContext::Event_listContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

std::vector<StreamDeclarationParser::Event_declarationContext *> StreamDeclarationParser::Event_listContext::event_declaration() {
  return getRuleContexts<StreamDeclarationParser::Event_declarationContext>();
}

StreamDeclarationParser::Event_declarationContext* StreamDeclarationParser::Event_listContext::event_declaration(size_t i) {
  return getRuleContext<StreamDeclarationParser::Event_declarationContext>(i);
}

std::vector<tree::TerminalNode *> StreamDeclarationParser::Event_listContext::COMMA() {
  return getTokens(StreamDeclarationParser::COMMA);
}

tree::TerminalNode* StreamDeclarationParser::Event_listContext::COMMA(size_t i) {
  return getToken(StreamDeclarationParser::COMMA, i);
}


size_t StreamDeclarationParser::Event_listContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleEvent_list;
}


std::any StreamDeclarationParser::Event_listContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitEvent_list(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Event_listContext* StreamDeclarationParser::event_list() {
  Event_listContext *_localctx = _tracker.createInstance<Event_listContext>(_ctx, getState());
  enterRule(_localctx, 12, StreamDeclarationParser::RuleEvent_list);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(73);
    event_declaration();
    setState(78);
    _errHandler->sync(this);
    _la = _input->LA(1);
    while (_la == StreamDeclarationParser::COMMA) {
      setState(74);
      match(StreamDeclarationParser::COMMA);
      setState(75);
      event_declaration();
      setState(80);
      _errHandler->sync(this);
      _la = _input->LA(1);
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Event_declarationContext ------------------------------------------------------------------

StreamDeclarationParser::Event_declarationContext::Event_declarationContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::Event_declarationContext::K_EVENT() {
  return getToken(StreamDeclarationParser::K_EVENT, 0);
}

StreamDeclarationParser::Event_nameContext* StreamDeclarationParser::Event_declarationContext::event_name() {
  return getRuleContext<StreamDeclarationParser::Event_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Event_declarationContext::LEFT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::LEFT_CURLY_BRACKET, 0);
}

StreamDeclarationParser::Attribute_dec_listContext* StreamDeclarationParser::Event_declarationContext::attribute_dec_list() {
  return getRuleContext<StreamDeclarationParser::Attribute_dec_listContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Event_declarationContext::RIGHT_CURLY_BRACKET() {
  return getToken(StreamDeclarationParser::RIGHT_CURLY_BRACKET, 0);
}


size_t StreamDeclarationParser::Event_declarationContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleEvent_declaration;
}


std::any StreamDeclarationParser::Event_declarationContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitEvent_declaration(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Event_declarationContext* StreamDeclarationParser::event_declaration() {
  Event_declarationContext *_localctx = _tracker.createInstance<Event_declarationContext>(_ctx, getState());
  enterRule(_localctx, 14, StreamDeclarationParser::RuleEvent_declaration);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(81);
    match(StreamDeclarationParser::K_EVENT);
    setState(82);
    event_name();
    setState(83);
    match(StreamDeclarationParser::LEFT_CURLY_BRACKET);
    setState(84);
    attribute_dec_list();
    setState(85);
    match(StreamDeclarationParser::RIGHT_CURLY_BRACKET);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Attribute_dec_listContext ------------------------------------------------------------------

StreamDeclarationParser::Attribute_dec_listContext::Attribute_dec_listContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

std::vector<StreamDeclarationParser::Attribute_declarationContext *> StreamDeclarationParser::Attribute_dec_listContext::attribute_declaration() {
  return getRuleContexts<StreamDeclarationParser::Attribute_declarationContext>();
}

StreamDeclarationParser::Attribute_declarationContext* StreamDeclarationParser::Attribute_dec_listContext::attribute_declaration(size_t i) {
  return getRuleContext<StreamDeclarationParser::Attribute_declarationContext>(i);
}

std::vector<tree::TerminalNode *> StreamDeclarationParser::Attribute_dec_listContext::COMMA() {
  return getTokens(StreamDeclarationParser::COMMA);
}

tree::TerminalNode* StreamDeclarationParser::Attribute_dec_listContext::COMMA(size_t i) {
  return getToken(StreamDeclarationParser::COMMA, i);
}


size_t StreamDeclarationParser::Attribute_dec_listContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleAttribute_dec_list;
}


std::any StreamDeclarationParser::Attribute_dec_listContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitAttribute_dec_list(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Attribute_dec_listContext* StreamDeclarationParser::attribute_dec_list() {
  Attribute_dec_listContext *_localctx = _tracker.createInstance<Attribute_dec_listContext>(_ctx, getState());
  enterRule(_localctx, 16, StreamDeclarationParser::RuleAttribute_dec_list);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    setState(96);
    _errHandler->sync(this);
    switch (_input->LA(1)) {
      case StreamDeclarationParser::RIGHT_CURLY_BRACKET: {
        enterOuterAlt(_localctx, 1);

        break;
      }

      case StreamDeclarationParser::IDENTIFIER: {
        enterOuterAlt(_localctx, 2);
        setState(88);
        attribute_declaration();
        setState(93);
        _errHandler->sync(this);
        _la = _input->LA(1);
        while (_la == StreamDeclarationParser::COMMA) {
          setState(89);
          match(StreamDeclarationParser::COMMA);
          setState(90);
          attribute_declaration();
          setState(95);
          _errHandler->sync(this);
          _la = _input->LA(1);
        }
        break;
      }

    default:
      throw NoViableAltException(this);
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Filter_declaration_listContext ------------------------------------------------------------------

StreamDeclarationParser::Filter_declaration_listContext::Filter_declaration_listContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

std::vector<StreamDeclarationParser::Filter_declarationContext *> StreamDeclarationParser::Filter_declaration_listContext::filter_declaration() {
  return getRuleContexts<StreamDeclarationParser::Filter_declarationContext>();
}

StreamDeclarationParser::Filter_declarationContext* StreamDeclarationParser::Filter_declaration_listContext::filter_declaration(size_t i) {
  return getRuleContext<StreamDeclarationParser::Filter_declarationContext>(i);
}

std::vector<tree::TerminalNode *> StreamDeclarationParser::Filter_declaration_listContext::COMMA() {
  return getTokens(StreamDeclarationParser::COMMA);
}

tree::TerminalNode* StreamDeclarationParser::Filter_declaration_listContext::COMMA(size_t i) {
  return getToken(StreamDeclarationParser::COMMA, i);
}


size_t StreamDeclarationParser::Filter_declaration_listContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleFilter_declaration_list;
}


std::any StreamDeclarationParser::Filter_declaration_listContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitFilter_declaration_list(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Filter_declaration_listContext* StreamDeclarationParser::filter_declaration_list() {
  Filter_declaration_listContext *_localctx = _tracker.createInstance<Filter_declaration_listContext>(_ctx, getState());
  enterRule(_localctx, 18, StreamDeclarationParser::RuleFilter_declaration_list);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(98);
    filter_declaration();
    setState(103);
    _errHandler->sync(this);
    _la = _input->LA(1);
    while (_la == StreamDeclarationParser::COMMA) {
      setState(99);
      match(StreamDeclarationParser::COMMA);
      setState(100);
      filter_declaration();
      setState(105);
      _errHandler->sync(this);
      _la = _input->LA(1);
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Attribute_declarationContext ------------------------------------------------------------------

StreamDeclarationParser::Attribute_declarationContext::Attribute_declarationContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Attribute_nameContext* StreamDeclarationParser::Attribute_declarationContext::attribute_name() {
  return getRuleContext<StreamDeclarationParser::Attribute_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Attribute_declarationContext::COLON() {
  return getToken(StreamDeclarationParser::COLON, 0);
}

StreamDeclarationParser::DatatypeContext* StreamDeclarationParser::Attribute_declarationContext::datatype() {
  return getRuleContext<StreamDeclarationParser::DatatypeContext>(0);
}


size_t StreamDeclarationParser::Attribute_declarationContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleAttribute_declaration;
}


std::any StreamDeclarationParser::Attribute_declarationContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitAttribute_declaration(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Attribute_declarationContext* StreamDeclarationParser::attribute_declaration() {
  Attribute_declarationContext *_localctx = _tracker.createInstance<Attribute_declarationContext>(_ctx, getState());
  enterRule(_localctx, 20, StreamDeclarationParser::RuleAttribute_declaration);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(106);
    attribute_name();
    setState(107);
    match(StreamDeclarationParser::COLON);
    setState(108);
    datatype();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Filter_declarationContext ------------------------------------------------------------------

StreamDeclarationParser::Filter_declarationContext::Filter_declarationContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Filter_nameContext* StreamDeclarationParser::Filter_declarationContext::filter_name() {
  return getRuleContext<StreamDeclarationParser::Filter_nameContext>(0);
}

tree::TerminalNode* StreamDeclarationParser::Filter_declarationContext::COLON() {
  return getToken(StreamDeclarationParser::COLON, 0);
}

StreamDeclarationParser::DatatypeContext* StreamDeclarationParser::Filter_declarationContext::datatype() {
  return getRuleContext<StreamDeclarationParser::DatatypeContext>(0);
}


size_t StreamDeclarationParser::Filter_declarationContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleFilter_declaration;
}


std::any StreamDeclarationParser::Filter_declarationContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitFilter_declaration(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Filter_declarationContext* StreamDeclarationParser::filter_declaration() {
  Filter_declarationContext *_localctx = _tracker.createInstance<Filter_declarationContext>(_ctx, getState());
  enterRule(_localctx, 22, StreamDeclarationParser::RuleFilter_declaration);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(110);
    filter_name();
    setState(111);
    match(StreamDeclarationParser::COLON);
    setState(112);
    datatype();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- DatatypeContext ------------------------------------------------------------------

StreamDeclarationParser::DatatypeContext::DatatypeContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::INT() {
  return getToken(StreamDeclarationParser::INT, 0);
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::STRING() {
  return getToken(StreamDeclarationParser::STRING, 0);
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::DOUBLE() {
  return getToken(StreamDeclarationParser::DOUBLE, 0);
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::BOOLEAN() {
  return getToken(StreamDeclarationParser::BOOLEAN, 0);
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::PRIMARY_TIME() {
  return getToken(StreamDeclarationParser::PRIMARY_TIME, 0);
}

tree::TerminalNode* StreamDeclarationParser::DatatypeContext::IDENTIFIER() {
  return getToken(StreamDeclarationParser::IDENTIFIER, 0);
}


size_t StreamDeclarationParser::DatatypeContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleDatatype;
}


std::any StreamDeclarationParser::DatatypeContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitDatatype(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::DatatypeContext* StreamDeclarationParser::datatype() {
  DatatypeContext *_localctx = _tracker.createInstance<DatatypeContext>(_ctx, getState());
  enterRule(_localctx, 24, StreamDeclarationParser::RuleDatatype);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(114);
    _la = _input->LA(1);
    if (!((((_la & ~ 0x3fULL) == 0) &&
      ((1ULL << _la) & 1153889074839289856) != 0))) {
    _errHandler->recoverInline(this);
    }
    else {
      _errHandler->reportMatch(this);
      consume();
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Event_nameContext ------------------------------------------------------------------

StreamDeclarationParser::Event_nameContext::Event_nameContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Any_nameContext* StreamDeclarationParser::Event_nameContext::any_name() {
  return getRuleContext<StreamDeclarationParser::Any_nameContext>(0);
}


size_t StreamDeclarationParser::Event_nameContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleEvent_name;
}


std::any StreamDeclarationParser::Event_nameContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitEvent_name(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Event_nameContext* StreamDeclarationParser::event_name() {
  Event_nameContext *_localctx = _tracker.createInstance<Event_nameContext>(_ctx, getState());
  enterRule(_localctx, 26, StreamDeclarationParser::RuleEvent_name);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(116);
    any_name();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Stream_nameContext ------------------------------------------------------------------

StreamDeclarationParser::Stream_nameContext::Stream_nameContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Any_nameContext* StreamDeclarationParser::Stream_nameContext::any_name() {
  return getRuleContext<StreamDeclarationParser::Any_nameContext>(0);
}


size_t StreamDeclarationParser::Stream_nameContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleStream_name;
}


std::any StreamDeclarationParser::Stream_nameContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitStream_name(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Stream_nameContext* StreamDeclarationParser::stream_name() {
  Stream_nameContext *_localctx = _tracker.createInstance<Stream_nameContext>(_ctx, getState());
  enterRule(_localctx, 28, StreamDeclarationParser::RuleStream_name);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(118);
    any_name();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Attribute_nameContext ------------------------------------------------------------------

StreamDeclarationParser::Attribute_nameContext::Attribute_nameContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

StreamDeclarationParser::Any_nameContext* StreamDeclarationParser::Attribute_nameContext::any_name() {
  return getRuleContext<StreamDeclarationParser::Any_nameContext>(0);
}


size_t StreamDeclarationParser::Attribute_nameContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleAttribute_name;
}


std::any StreamDeclarationParser::Attribute_nameContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitAttribute_name(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Attribute_nameContext* StreamDeclarationParser::attribute_name() {
  Attribute_nameContext *_localctx = _tracker.createInstance<Attribute_nameContext>(_ctx, getState());
  enterRule(_localctx, 30, StreamDeclarationParser::RuleAttribute_name);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(120);
    any_name();
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Filter_nameContext ------------------------------------------------------------------

StreamDeclarationParser::Filter_nameContext::Filter_nameContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::Filter_nameContext::FILTER_IDENTIFIER() {
  return getToken(StreamDeclarationParser::FILTER_IDENTIFIER, 0);
}


size_t StreamDeclarationParser::Filter_nameContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleFilter_name;
}


std::any StreamDeclarationParser::Filter_nameContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitFilter_name(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Filter_nameContext* StreamDeclarationParser::filter_name() {
  Filter_nameContext *_localctx = _tracker.createInstance<Filter_nameContext>(_ctx, getState());
  enterRule(_localctx, 32, StreamDeclarationParser::RuleFilter_name);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(122);
    match(StreamDeclarationParser::FILTER_IDENTIFIER);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- Any_nameContext ------------------------------------------------------------------

StreamDeclarationParser::Any_nameContext::Any_nameContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::Any_nameContext::IDENTIFIER() {
  return getToken(StreamDeclarationParser::IDENTIFIER, 0);
}


size_t StreamDeclarationParser::Any_nameContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleAny_name;
}


std::any StreamDeclarationParser::Any_nameContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitAny_name(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::Any_nameContext* StreamDeclarationParser::any_name() {
  Any_nameContext *_localctx = _tracker.createInstance<Any_nameContext>(_ctx, getState());
  enterRule(_localctx, 34, StreamDeclarationParser::RuleAny_name);

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(124);
    match(StreamDeclarationParser::IDENTIFIER);
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

//----------------- KeywordContext ------------------------------------------------------------------

StreamDeclarationParser::KeywordContext::KeywordContext(ParserRuleContext *parent, size_t invokingState)
  : ParserRuleContext(parent, invokingState) {
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_ALL() {
  return getToken(StreamDeclarationParser::K_ALL, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_AND() {
  return getToken(StreamDeclarationParser::K_AND, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_ANY() {
  return getToken(StreamDeclarationParser::K_ANY, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_AS() {
  return getToken(StreamDeclarationParser::K_AS, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_BY() {
  return getToken(StreamDeclarationParser::K_BY, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_CONSUME() {
  return getToken(StreamDeclarationParser::K_CONSUME, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_CREATE() {
  return getToken(StreamDeclarationParser::K_CREATE, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_DISTINCT() {
  return getToken(StreamDeclarationParser::K_DISTINCT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_EVENT() {
  return getToken(StreamDeclarationParser::K_EVENT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_EVENTS() {
  return getToken(StreamDeclarationParser::K_EVENTS, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_FILTER() {
  return getToken(StreamDeclarationParser::K_FILTER, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_FROM() {
  return getToken(StreamDeclarationParser::K_FROM, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_HOURS() {
  return getToken(StreamDeclarationParser::K_HOURS, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_IN() {
  return getToken(StreamDeclarationParser::K_IN, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_LAST() {
  return getToken(StreamDeclarationParser::K_LAST, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_LIKE() {
  return getToken(StreamDeclarationParser::K_LIKE, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_MAX() {
  return getToken(StreamDeclarationParser::K_MAX, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_MINUTES() {
  return getToken(StreamDeclarationParser::K_MINUTES, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_NEXT() {
  return getToken(StreamDeclarationParser::K_NEXT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_NONE() {
  return getToken(StreamDeclarationParser::K_NONE, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_NOT() {
  return getToken(StreamDeclarationParser::K_NOT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_OR() {
  return getToken(StreamDeclarationParser::K_OR, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_PARTITION() {
  return getToken(StreamDeclarationParser::K_PARTITION, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_SECONDS() {
  return getToken(StreamDeclarationParser::K_SECONDS, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_SELECT() {
  return getToken(StreamDeclarationParser::K_SELECT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_STREAM() {
  return getToken(StreamDeclarationParser::K_STREAM, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_STRICT() {
  return getToken(StreamDeclarationParser::K_STRICT, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_UNLESS() {
  return getToken(StreamDeclarationParser::K_UNLESS, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_WHERE() {
  return getToken(StreamDeclarationParser::K_WHERE, 0);
}

tree::TerminalNode* StreamDeclarationParser::KeywordContext::K_WITHIN() {
  return getToken(StreamDeclarationParser::K_WITHIN, 0);
}


size_t StreamDeclarationParser::KeywordContext::getRuleIndex() const {
  return StreamDeclarationParser::RuleKeyword;
}


std::any StreamDeclarationParser::KeywordContext::accept(tree::ParseTreeVisitor *visitor) {
  if (auto parserVisitor = dynamic_cast<StreamDeclarationParserVisitor*>(visitor))
    return parserVisitor->visitKeyword(this);
  else
    return visitor->visitChildren(this);
}

StreamDeclarationParser::KeywordContext* StreamDeclarationParser::keyword() {
  KeywordContext *_localctx = _tracker.createInstance<KeywordContext>(_ctx, getState());
  enterRule(_localctx, 36, StreamDeclarationParser::RuleKeyword);
  size_t _la = 0;

#if __cplusplus > 201703L
  auto onExit = finally([=, this] {
#else
  auto onExit = finally([=] {
#endif
    exitRule();
  });
  try {
    enterOuterAlt(_localctx, 1);
    setState(126);
    _la = _input->LA(1);
    if (!((((_la & ~ 0x3fULL) == 0) &&
      ((1ULL << _la) & 2147483646) != 0))) {
    _errHandler->recoverInline(this);
    }
    else {
      _errHandler->reportMatch(this);
      consume();
    }
   
  }
  catch (RecognitionException &e) {
    _errHandler->reportError(this, e);
    _localctx->exception = std::current_exception();
    _errHandler->recover(this, _localctx->exception);
  }

  return _localctx;
}

void StreamDeclarationParser::initialize() {
  ::antlr4::internal::call_once(streamdeclarationparserParserOnceFlag, streamdeclarationparserParserInitialize);
}
