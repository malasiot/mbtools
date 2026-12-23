#pragma once

#include <string>
#include <fstream>
#include <deque>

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
            
        if ( cursor_ == end_) return ;
        char c = *cursor_++ ;
       
        if ( c  == '\n' ) {
             column_ = 1 ; 
             line_ ++ ;
        } else {
            column_++ ;
        }
        
    }

    std::string::const_iterator cursor_, end_ ;
    size_t column_ = 1;
    size_t line_ = 1;
} ;
    
struct Token {
    enum Type { STRING, 
        FLOAT, INTEGER, BOOLEAN, NAME, LPAREN, RPAREN, LBRACKET, RBRACKET,
        PLUS, MINUS, DIV, MOD, MULT, ASSIGN, EQUALS, NOT_EQUALS, LESS, GREATER,
        LESS_OR_EQUAL, GREATER_OR_EQUAL, END, ERROR, AT, NOT, POWER, AND, OR,
        IN, COMMA, QUESTION, COLON, TILDE } ;

    Token(Type type, Cursor start, Cursor end, const Variant &v = {}):
        type_(type), begin_(start), end_(end), val_(v) {}

    std::string toString() const ;

    Cursor begin_, end_ ;

    Variant val_{} ;
    Type type_ ;

};

class Tokenizer {
public:
    Tokenizer(const std::string &src): src_(src), cursor_(src_) {}

    Token next() ;
    const Token &peek(size_t offset = 0) ;

    bool match(Token::Type type) ;
    bool expect(Token::Type type);
    bool expect(Token::Type, Token &);
    bool hasNext() ;

private:

    std::string src_;
    Cursor cursor_ ;
    std::deque<Token> lookahead_;
    
private:

    char peekChar(size_t offset = 0) const noexcept ;
    bool matchChar(char c) ;
    Token scan() ;
    void skipSpace() ;
    Token scanNumber(const Cursor &start) ;
    Token scanName(char c, const Cursor &start) ;
    bool decodeUnicode(uint &cp) ;
   
    void eatComment(const Cursor &start) ;

    Token scanString(const Cursor &start) ;
    bool parseRegexString(std::string &val) ;
   
    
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

