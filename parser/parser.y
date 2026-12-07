%code requires {
#include "ast.h"
}

%{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ast.h"
#include "diag.h"

int yylex(void);
void yyerror(const char *message);
Ast *ast_root = NULL;

/* The lexer has already reported the diagnostic for an invalid token, so the
   parser must not add a second one for the lookahead it rejects. */
extern int yychar;
%}

%union {
    long integer;
    char *text;
    Ast *node;
}

%token BEGIN_UPL END_UPL INT_TYPE BOOL_TYPE IF THEN ELSE DO WHILE FOR PRINT RETURN
%token GT GE EQ INVALID LT LE NE NOT MINUS SLASH PERCENT ANDAND OROR
%token TRUE FALSE
%token <text> IDENTIFIER
%token <integer> INTEGER_LITERAL
%type <text> type
%type <node> program top_items top_item items item block statement declaration
%type <node> funcdef params param_list param args arg_list
%type <node> for_init optional_init for_update optional_condition
%type <node> expression or_expr and_expr equality relational additive term unary primary
%destructor { free($$); } <text>
%destructor { ast_free($$); } <node>

%locations
%define parse.error detailed
%start program

%%
program
    : BEGIN_UPL top_items END_UPL
      { ast_root = ast_make(AST_PROGRAM, "UPL", @1.first_line, @1.first_column, $2, NULL, NULL);
        $$ = NULL; }
    ;

top_items
    : %empty                         { $$ = NULL; }
    | top_items top_item             { $$ = ast_append($1, $2); }
    | top_items error ';'            { $$ = $1; yyerrok; }
    ;

top_item
    : funcdef                        { $$ = $1; }
    | item                           { $$ = $1; }
    ;

funcdef
    : type IDENTIFIER '(' params ')' block
      { $$ = ast_make(AST_FUNC, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      $4, $6);
        free($1); free($2); }
    ;

params
    : %empty                         { $$ = NULL; }
    | param_list                     { $$ = $1; }
    ;

param_list
    : param                          { $$ = $1; }
    | param_list ',' param           { $$ = ast_append($1, $3); }
    ;

param
    : type IDENTIFIER
      { $$ = ast_make(AST_PARAM, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      NULL, NULL);
        free($1); free($2); }
    ;

args
    : %empty                         { $$ = NULL; }
    | arg_list                       { $$ = $1; }
    ;

arg_list
    : expression                     { $$ = $1; }
    | arg_list ',' expression        { $$ = ast_append($1, $3); }
    ;

items
    : %empty                         { $$ = NULL; }
    | items item                     { $$ = ast_append($1, $2); }
    | items error ';'                { $$ = $1; yyerrok; }
    ;

item
    : declaration ';'                { $$ = $1; }
    | statement                      { $$ = $1; }
    ;

type
    : INT_TYPE                       { $$ = ast_strdup("int"); }
    | BOOL_TYPE                      { $$ = ast_strdup("bool"); }
    ;

declaration
    : type IDENTIFIER
      { $$ = ast_make(AST_DECL, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      NULL, NULL); free($1); free($2); }
    | type IDENTIFIER '=' expression
      { $$ = ast_make(AST_DECL, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      $4, NULL); free($1); free($2); }
    ;

block
    : '{' items '}'
      { $$ = ast_make(AST_BLOCK, NULL, @1.first_line, @1.first_column, $2, NULL, NULL); }
    ;

statement
    : block                          { $$ = $1; }
    | IDENTIFIER '=' expression ';'
      { $$ = ast_make(AST_ASSIGN, $1, @1.first_line, @1.first_column, $3, NULL, NULL); free($1); }
    | IF '(' expression ')' THEN block
      { $$ = ast_make(AST_IF, NULL, @1.first_line, @1.first_column, $3, $6, NULL); }
    | IF '(' expression ')' THEN block ELSE block
      { $$ = ast_make(AST_IF, NULL, @1.first_line, @1.first_column, $3, $6, $8); }
    | DO block WHILE '(' expression ')' ';'
      { $$ = ast_make(AST_DO_WHILE, NULL, @1.first_line, @1.first_column, $2, $5, NULL); }
    | FOR '(' optional_init ';' optional_condition ';' for_update ')' block
      { $$ = ast_make(AST_FOR, NULL, @1.first_line, @1.first_column, $3, $5,
                      ast_make(AST_FOR_TAIL, NULL, @7.first_line, @7.first_column, $7, $9, NULL)); }
    | PRINT '(' expression ')' ';'
      { $$ = ast_make(AST_PRINT, NULL, @1.first_line, @1.first_column, $3, NULL, NULL); }
    | RETURN expression ';'
      { $$ = ast_make(AST_RETURN, NULL, @1.first_line, @1.first_column, $2, NULL, NULL); }
    ;

optional_init
    : %empty                         { $$ = NULL; }
    | for_init                       { $$ = $1; }
    ;

for_init
    : type IDENTIFIER
      { $$ = ast_make(AST_DECL, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      NULL, NULL); free($1); free($2); }
    | type IDENTIFIER '=' expression
      { $$ = ast_make(AST_DECL, $1, @1.first_line, @1.first_column,
                      ast_make(AST_IDENTIFIER, $2, @2.first_line, @2.first_column, NULL, NULL, NULL),
                      $4, NULL); free($1); free($2); }
    | IDENTIFIER '=' expression
      { $$ = ast_make(AST_ASSIGN, $1, @1.first_line, @1.first_column, $3, NULL, NULL); free($1); }
    ;

optional_condition
    : %empty                         { $$ = NULL; }
    | expression                     { $$ = $1; }
    ;

for_update
    : %empty                         { $$ = NULL; }
    | IDENTIFIER '=' expression
      { $$ = ast_make(AST_ASSIGN, $1, @1.first_line, @1.first_column, $3, NULL, NULL); free($1); }
    ;

expression
    : or_expr                        { $$ = $1; }
    ;

or_expr
    : and_expr                       { $$ = $1; }
    | or_expr OROR and_expr          { $$ = ast_make(AST_BINARY, "||", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

and_expr
    : equality                       { $$ = $1; }
    | and_expr ANDAND equality       { $$ = ast_make(AST_BINARY, "&&", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

equality
    : relational                     { $$ = $1; }
    | equality EQ relational         { $$ = ast_make(AST_BINARY, "==", @1.first_line, @1.first_column, $1, $3, NULL); }
    | equality NE relational         { $$ = ast_make(AST_BINARY, "!=", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

relational
    : additive                       { $$ = $1; }
    | relational LT additive         { $$ = ast_make(AST_BINARY, "<", @1.first_line, @1.first_column, $1, $3, NULL); }
    | relational LE additive         { $$ = ast_make(AST_BINARY, "<=", @1.first_line, @1.first_column, $1, $3, NULL); }
    | relational GT additive         { $$ = ast_make(AST_BINARY, ">", @1.first_line, @1.first_column, $1, $3, NULL); }
    | relational GE additive         { $$ = ast_make(AST_BINARY, ">=", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

additive
    : term                           { $$ = $1; }
    | additive '+' term              { $$ = ast_make(AST_BINARY, "+", @1.first_line, @1.first_column, $1, $3, NULL); }
    | additive MINUS term            { $$ = ast_make(AST_BINARY, "-", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

term
    : unary                          { $$ = $1; }
    | term '*' unary                 { $$ = ast_make(AST_BINARY, "*", @1.first_line, @1.first_column, $1, $3, NULL); }
    | term SLASH unary               { $$ = ast_make(AST_BINARY, "/", @1.first_line, @1.first_column, $1, $3, NULL); }
    | term PERCENT unary             { $$ = ast_make(AST_BINARY, "%", @1.first_line, @1.first_column, $1, $3, NULL); }
    ;

unary
    : MINUS unary                    { $$ = ast_make(AST_UNARY, "-", @1.first_line, @1.first_column, $2, NULL, NULL); }
    | NOT unary                      { $$ = ast_make(AST_UNARY, "!", @1.first_line, @1.first_column, $2, NULL, NULL); }
    | primary                        { $$ = $1; }
    ;

primary
    : INTEGER_LITERAL                { $$ = ast_integer($1, @1.first_line, @1.first_column); }
    | TRUE                           { $$ = ast_bool(1, @1.first_line, @1.first_column); }
    | FALSE                          { $$ = ast_bool(0, @1.first_line, @1.first_column); }
    | IDENTIFIER                     { $$ = ast_make(AST_IDENTIFIER, $1, @1.first_line, @1.first_column, NULL, NULL, NULL); free($1); }
    | IDENTIFIER '(' args ')'
      { $$ = ast_make(AST_CALL, $1, @1.first_line, @1.first_column, $3, NULL, NULL); free($1); }
    | '(' expression ')'             { $$ = $2; }
    ;

%%

static const char *syntax_code(const char *message) {
    if (strstr(message, "end of file") != NULL) return "S05";
    if (strstr(message, "expecting ';'") != NULL) return "S02";
    if (strstr(message, "expecting THEN") != NULL) return "S03";
    if (strstr(message, "expecting IDENTIFIER or INTEGER_LITERAL") != NULL) return "S04";
    return "S01";
}

void yyerror(const char *message) {
    const char *body = message;
    char friendly[256];
    const char *tokens[] = {"BEGIN_UPL", "END_UPL", "INT_TYPE", "BOOL_TYPE", "IF", "THEN",
                            "ELSE", "DO", "WHILE", "FOR", "PRINT", "RETURN", "IDENTIFIER",
                            "INTEGER_LITERAL", "TRUE", "FALSE"};
    const char *names[] = {"'begin'", "'end'", "'int'", "'bool'", "'if'", "'then'", "'else'",
                           "'do'", "'while'", "'for'", "'print'", "'return'", "identifier",
                           "integer", "'true'", "'false'"};
    size_t token_index;

    if (yychar == INVALID) return;
    if (strncmp(body, "syntax error, ", 14) == 0) {
        body += 14;
    } else if (strcmp(body, "syntax error") == 0) {
        body = "unexpected input";
    }
    snprintf(friendly, sizeof(friendly), "%s", body);
    for (token_index = 0; token_index < sizeof(tokens) / sizeof(tokens[0]); ++token_index) {
        char needle[64];
        char *at;
        snprintf(needle, sizeof(needle), " %s", tokens[token_index]);
        at = strstr(friendly, needle);
        if (at != NULL) {
            char replaced[256];
            const size_t prefix = (size_t)(at - friendly) + 1;
            snprintf(replaced, sizeof(replaced), "%.*s%s%s", (int)prefix, friendly,
                     names[token_index], at + strlen(needle));
            snprintf(friendly, sizeof(friendly), "%s", replaced);
        }
    }
    diag_error(DIAG_SYNTAX, yylloc.first_line, yylloc.first_column, syntax_code(message), "%s",
               friendly);
}
