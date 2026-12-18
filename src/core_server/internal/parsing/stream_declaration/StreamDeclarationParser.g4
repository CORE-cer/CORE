parser grammar StreamDeclarationParser;

options {
  tokenVocab = StreamDeclarationLexer;
}

parse
 : (core_stmt | error )* EOF
 ;

error
 : UNEXPECTED_CHAR
   {
     throw new RuntimeException("UNEXPECTED_CHAR=" + $UNEXPECTED_CHAR.text);
   }
 ;

core_stmt
 : core_declaration
 ;

core_declaration
 : stream_declaration
 | stream_update
 ;

stream_declaration
 : K_CREATE K_STREAM stream_name '{' event_list '}'
 ;

stream_update
 : K_UPDATE K_STREAM stream_name K_EVENT event_name K_ADD '{' filter_declaration_list '}'
 ;

event_list
 : event_declaration ( ',' event_declaration )*
 ;

event_declaration
 : K_EVENT event_name '{' attribute_dec_list '}'
 ;

attribute_dec_list
 :
 | attribute_declaration ( ',' attribute_declaration )*
 ;

filter_declaration_list
 : filter_declaration ( ',' filter_declaration )*
 ;

attribute_declaration
 : attribute_name ':' datatype
 ;

filter_declaration
 : filter_name ':' datatype
 ;

datatype
 : 'int'
 | 'string'
 | 'double'
 | 'boolean'
 | PRIMARY_TIME
 | IDENTIFIER
 ;


event_name
 : any_name
 ;

stream_name
 : any_name
 ;

attribute_name
 : any_name
 ;

filter_name
 : FILTER_IDENTIFIER
 ;

any_name
 : IDENTIFIER
 ;

keyword
 : K_ALL
 | K_AND
 | K_ANY
 | K_AS
 | K_BY
 | K_CONSUME
 | K_CREATE
 | K_DISTINCT
 | K_EVENT
 | K_EVENTS
 | K_FILTER
 | K_FROM
 | K_HOURS
 | K_IN
 | K_LAST
 | K_LIKE
 | K_MAX
 | K_MINUTES
 | K_NEXT
 | K_NONE
 | K_NOT
 | K_OR
 | K_PARTITION
 | K_SECONDS
 | K_SELECT
 | K_STREAM
 | K_STRICT
 | K_UNLESS
 | K_WHERE
 | K_WITHIN
 ;
