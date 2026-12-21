#pragma once

#include <string>
#include <fstream>

#include "variant.hpp"

 struct Cursor {
    Cursor(const std::string &src): cursor_(src.begin()), end_(src.end()) {}

    operator bool () const { return cursor_ != end_ ; }
    char operator * () const { return *cursor_ ; }
    Cursor& operator++() { advance(); return *this ; }
    Cursor operator++(int) {
    Cursor p(*this) ;
        advance() ;
        return p ;
    }

    void advance() {
            // skip new line characters
        column_++ ;

        if ( cursor_ != end_ && *cursor_ == '\n' ) {
             column_ = 1 ; line_ ++ ;
        }
        cursor_ ++ ;
    }

    std::string::const_iterator cursor_, end_ ;
    size_t column_ = 1;
    size_t line_ = 1;
} ;
    
struct Token {
    enum Type { STRING, 
        FLOAT, INTEGER, BOOLEAN, NAME, LPAREN, RPAREN, PLUS, MINUS, DIV, MOD, ASSIGN, EQUALS, NOT_EQUALS, LESS, GREATER, LESS_OR_EQUAL, GREATER_OR_EQUAL,
                    END, ERROR, AT } ;

    Token(Type type, Cursor start, Cursor end, const Variant &v = {}):
        type_(type), begin_(start), end_(end), val_(v) {}

    Cursor begin_, end_ ;

    Variant val_{} ;
    Type type_ ;

};

class Tokenizer {
public:
    Tokenizer(const std::string &src): src_(src), cursor_(src) {}

    Token next() ;
    const Token &peek() ;
    bool match(Token::Type type) ;
    bool expect(Token::Type, Token &);
    bool hasNext() ;

private:

    const std::string &src_ ;
    Cursor cursor_ ;
    std::deque<Token> lookahead_;
    
private:

    char peekChar(size_t offset = 0) const noexcept ;
    bool matchChar(char c) ;
    Token scan() ;
    void skipSpace() ;
    Token scanNumber(const Cursor &start) ;
    Token scanName(const Cursor &start) ;
    bool decodeUnicode(uint &cp) ;

    bool expect(char c) ;
    bool expect(const char *str, bool backtrack=false) ;
    void eatComment(const Cursor &start) ;

    Token scanString(const Cursor &start) ;
    bool parseRegexString(std::string &val) ;
   
    bool parseName(std::string &name) ;
    bool parseIdentifier(std::string &name) ;
    
    void throwException(const std::string &msg, const Cursor &c) ;
};


class ParseException {
public:
    ParseException(const std::string &msg, size_t line, size_t col): msg_(msg), line_(line), col_(col) {}

    std::string what() const {
        return msg_ + " @" + std::to_string(line_) + "(" + std::to_string(col_) + ")";
    }

    size_t line_, col_ ;
    std::string msg_;
};

