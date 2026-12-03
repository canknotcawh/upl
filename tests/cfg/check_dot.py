"""Check the Graphviz DOT subset that `upl --dump-cfg` writes.

The machine that runs these tests has no Graphviz, so this reads the output with
a small recursive-descent parser instead. It accepts the constructs the dump
uses and rejects anything else, including an unbalanced quote or bracket.
"""

import re
import sys

TOKEN = re.compile(
    r'\s*(?:(?P<string>"(?:\\.|[^"\\])*")'
    r'|(?P<edge>->)'
    r'|(?P<id>[A-Za-z0-9_.\-]+)'
    r'|(?P<punct>[{};,=\[\]()]))'
)


class Rejected(Exception):
    pass


def tokenize(text):
    tokens = []
    index = 0
    while index < len(text):
        match = TOKEN.match(text, index)
        if match is None:
            if text[index:].strip() == "":
                break
            raise Rejected("unexpected %r at offset %d" % (text[index], index))
        tokens.append((match.lastgroup, match.group(match.lastgroup), index))
        index = match.end()
    return tokens


class Parser:
    def __init__(self, tokens):
        self.tokens = tokens
        self.index = 0

    def peek(self, kind=None, value=None):
        if self.index >= len(self.tokens):
            return None
        token = self.tokens[self.index]
        if kind is not None and token[0] != kind:
            return None
        if value is not None and token[1] != value:
            return None
        return token

    def take(self, kind, value=None):
        token = self.peek(kind, value)
        if token is None:
            found = "end of file" if self.index >= len(self.tokens) else repr(self.tokens[self.index][1])
            expected = value if value is not None else kind
            raise Rejected("expected %s, found %s" % (expected, found))
        self.index += 1
        return token

    def graph(self):
        self.take("id", "digraph")
        self.take("id")
        self.take("punct", "{")
        while self.peek("punct", "}") is None:
            self.statement()
        self.take("punct", "}")
        if self.index != len(self.tokens):
            raise Rejected("text after the closing brace")

    def statement(self):
        if self.peek("id", "subgraph") is not None:
            self.take("id", "subgraph")
            self.take("id")
            self.take("punct", "{")
            while self.peek("punct", "}") is None:
                self.statement()
            self.take("punct", "}")
        elif self.peek("id", "node") is not None:
            self.take("id", "node")
            self.attributes()
            self.take("punct", ";")
        else:
            self.take("id")
            if self.peek("punct", "=") is not None:
                self.take("punct", "=")
                token = self.peek()
                if token is None or token[0] not in ("string", "id"):
                    raise Rejected("expected an attribute value")
                self.index += 1
            elif self.peek("edge") is not None:
                self.take("edge")
                self.take("id")
            if self.peek("punct", "[") is not None:
                self.attributes()
            self.take("punct", ";")

    def attributes(self):
        self.take("punct", "[")
        while self.peek("punct", "]") is None:
            self.take("id")
            self.take("punct", "=")
            token = self.peek()
            if token is None or token[0] not in ("string", "id"):
                raise Rejected("expected an attribute value")
            self.index += 1
            if self.peek("punct", ",") is not None:
                self.take("punct", ",")
        self.take("punct", "]")


def check(text):
    Parser(tokenize(text)).graph()


def main(paths):
    failed = 0
    for path in paths:
        with open(path, encoding="utf-8") as source:
            text = source.read()
        try:
            check(text)
        except Rejected as error:
            print("%s: %s" % (path, error), file=sys.stderr)
            failed += 1
        else:
            print("ok DOT %s" % path)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
