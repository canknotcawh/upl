%option noyywrap noinput nounput yylineno
%x COMMENT
%{
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include "parser.tab.h"
#include "ast.h"
#include "diag.h"

static int comment_start_line = 1;
static int comment_start_column = 1;
static int scan_line = 1;
static int scan_column = 1;

#define YY_USER_ACTION do { \
    int i; \
    yylloc.first_line = scan_line; \
    yylloc.first_column = scan_column; \
    for (i = 0; i < yyleng; ++i) { \
        if (yytext[i] == '\n') { ++scan_line; scan_column = 1; } \
        else { ++scan_column; } \
    } \
    yylloc.last_line = scan_line; \
    yylloc.last_column = scan_column > 1 ? scan_column - 1 : 1; \
} while (0);
%}

LETTER      [A-Za-z]
VALID_ID    {LETTER}+([0-9]*)
INVALID_ID  {LETTER}+[0-9]+{LETTER}[A-Za-z0-9]*

%%

"begin"         return BEGIN_UPL;
"end"           return END_UPL;
"int"           return INT_TYPE;
"bool"          return BOOL_TYPE;
"if"            return IF;
"then"          return THEN;
"else"          return ELSE;
"do"            return DO;
"while"         return WHILE;
"for"           return FOR;
"print"         return PRINT;
"return"        return RETURN;
"true"          return TRUE;
"false"         return FALSE;

"=="            return EQ;
"!="            return NE;
">="            return GE;
"<="            return LE;
"&&"            return ANDAND;
"||"            return OROR;
">"             return GT;
"<"             return LT;
"!"             return NOT;
"-"             return MINUS;
"/"             return SLASH;
"%"             return PERCENT;

{INVALID_ID}     { diag_error(DIAG_LEXICAL, yylloc.first_line, yylloc.first_column, "L02",
                               "identifier '%s' has digits before trailing letters", yytext);
                   return INVALID; }
{VALID_ID}       { yylval.text = ast_strdup(yytext); return IDENTIFIER; }
[0-9]+           {
                    char *end;
                    long value;
                    errno = 0;
                    value = strtol(yytext, &end, 10);
                    if (errno == ERANGE || end == yytext || *end != '\0') {
                        diag_error(DIAG_LEXICAL, yylloc.first_line, yylloc.first_column, "L03",
                                   "integer literal '%s' is outside the supported range (0..%ld)",
                                   yytext, LONG_MAX);
                        return INVALID;
                    }
                    yylval.integer = value;
                    return INTEGER_LITERAL;
                 }

"//"[^\n]*      { /* single-line comment */ }
"/*"            { comment_start_line = yylloc.first_line; comment_start_column = yylloc.first_column; BEGIN(COMMENT); }
<COMMENT>"*/"    { BEGIN(INITIAL); }
<COMMENT>\n      { /* yylineno is updated by Flex */ }
<COMMENT>.       { /* ignore comment contents */ }
<COMMENT><<EOF>> {
                    diag_error(DIAG_LEXICAL, comment_start_line, comment_start_column, "L04",
                               "unterminated block comment");
                    BEGIN(INITIAL);
                    return INVALID;
                 }

[ \t\r\n]+     { /* whitespace */ }
[{}();=+*,]       { return yytext[0]; }
.                { diag_error(DIAG_LEXICAL, yylloc.first_line, yylloc.first_column, "L01",
                               "unexpected character '%s'", yytext);
                   return INVALID; }

%%
