CC = gcc
LOCAL_TOOLS = $(CURDIR)/.tools/usr/bin
FLEX = $(if $(wildcard $(LOCAL_TOOLS)/flex),$(LOCAL_TOOLS)/flex,flex)
BISON = $(if $(wildcard $(LOCAL_TOOLS)/bison),$(LOCAL_TOOLS)/bison,bison)
M4 = $(if $(wildcard $(LOCAL_TOOLS)/m4),$(LOCAL_TOOLS)/m4,m4)
CFLAGS = -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic -Iparser -Idiag -Isemantic -Iinclude
PYTHON = python3

SOURCES = main.c parser/ast.c parser/parser.tab.c scanner.c diag/diag.c \
                semantic/type.c semantic/symbol.c semantic/sema.c semantic/flow.c \
          src/tac.c src/opt.c	src/cfg.c src/ir.c src/pass.c src/passes.c src/stackir.c src/jasmin.c \
          src/uplog.c
HEADERS = parser/ast.h parser/parser.tab.h diag/diag.h \
          semantic/type.h semantic/symbol.h semantic/sema.h \
          semantic/flow.h include/tac.h include/opt.h include/cfg.h include/ir.h \
          include/pass.h include/jasmin.h include/uplog.h

all: upl

.DELETE_ON_ERROR:

parser/parser.tab.c parser/parser.tab.h: parser/parser.y parser/ast.h
	PATH="$(LOCAL_TOOLS):$$PATH" $(BISON) -Wall -d -o parser/parser.tab.c parser/parser.y

scanner.c: lexer/lexer.l parser/parser.tab.h parser/ast.h
	PATH="$(LOCAL_TOOLS):$$PATH" M4="$(M4)" $(FLEX) -o scanner.c lexer/lexer.l

upl: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(SOURCES)

test: upl
	$(PYTHON) tests/run_tests.py

check: upl
	$(PYTHON) tests/run_tests.py
	sh tests/codegen/run-tests.sh
	sh tests/runtime/run-tests.sh
	sh tests/opt/run-tests.sh
	sh tests/cfg/run-tests.sh
	sh tests/ir/run-tests.sh
	sh tests/optimization/run-tests.sh
	$(PYTHON) tests/output/run_tests.py

clean:
	rm -f upl upl.exe scanner.c parser/parser.tab.c parser/parser.tab.h
	rm -rf tests/__pycache__

.PHONY: all clean test check
