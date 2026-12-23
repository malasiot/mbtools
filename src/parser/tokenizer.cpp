#include "tokenizer.hpp"

#include <charconv>

std::string Token::toString() const {
    switch ( type_ ) {
        case Token::AT: 
            return "@";
        case Token::LPAREN: 
            return "(";
        case Token::RPAREN: 
            return ")";
        case Token::LBRACKET:
            return "[";
        case Token::RBRACKET:
            return "]";
        case Token::ASSIGN:
            return "=";
        case Token::PLUS:
            return "+";
        case Token::MINUS:
            return "-";
        case Token::MULT:
            return "*";
        case Token::EQUALS:
            return "==";
        case Token::LESS:
            return "<";
        case Token::DIV:
            return "/";
        case Token::MOD:
            return "%";
        case Token::POWER:
            return "^";
        case Token::END:
            return "EOF";
        case Token::BOOLEAN:
            return val_.toBoolean() ? "true" : "false" ;
        case Token::ERROR:
            return "INVALID TOKEN" ;
        case Token::NOT:
            return "NOT";
        case Token::AND:
            return "&&";
        case Token::OR:
            return "||";
        case Token::IN:
            return "in";
        case Token::COMMA:
            return ",";
        case Token::QUESTION:
            return "?";
        case Token::COLON:
            return ":";
        case Token::TILDE:
            return "~";
        case Token::LESS_OR_EQUAL:
            return "<=";
        case Token::GREATER:
            return ">";
        case Token::GREATER_OR_EQUAL:
            return ">=";
        case Token::NOT_EQUALS:
            return "!=";
        case Token::FLOAT: 
            return std::to_string(val_.toFloat()) ;
        case Token::INTEGER:
            return std::to_string(val_.toSignedInteger()) ;
        case Token::STRING:
            return "'" + val_.toString() + "'";
        case Token::NAME:
            return "name: " + val_.toString() ;
    }
    return "UNKNOWN TOKEN";
}

bool Tokenizer::matchChar(char c) {
    if ( !cursor_ || *cursor_ != c ) 
        return false ;
    cursor_.advance(); // Consumes the char and updates line_/column_
    return true;
}

char Tokenizer::peekChar(size_t offset) const noexcept {
    if (offset >= static_cast<size_t>(cursor_.end_ - cursor_.cursor_)) return 0;
    else return *(cursor_.cursor_ + offset) ;
}


void Tokenizer::skipSpace() {
    while ( cursor_ ) {
        char c = *cursor_ ;
        if ( std::isspace(static_cast<unsigned char>(c)) ) ++cursor_ ;
        else return ;
    }
}

void Tokenizer::eatComment(const Cursor &start)
{
    while ( cursor_ ) {
        if ( peekChar(0) == '*' && peekChar(1) == '/') {
            cursor_.advance() ;
            cursor_.advance() ;
            return ;
        }
        cursor_.advance();
    }

    throwException("unclosed comment", start) ;
}

Token Tokenizer::scanNumber(const Cursor &start) {
    bool is_float = false;

    // 1. Consume leading integer digits
    while ( std::isdigit(static_cast<unsigned char>(peekChar()))) {
        cursor_.advance() ;
    }

    if ( peekChar() == '.' && std::isdigit(static_cast<unsigned char>(peekChar(1)))) {
        is_float = true;
        cursor_.advance(); // consume '.'

        while (std::isdigit(static_cast<unsigned char>(peekChar(0)))) {
            cursor_.advance();
        }
    }

    // 3. Check for optional exponent: 'e' or 'E' (e.g., 1e5, 2.5e-3, 4E+2)
    if ( peekChar() == 'e' || peekChar() == 'E') {
        char next = peekChar(1);
        char after_sign = peekChar(2);

        bool has_digits = std::isdigit(static_cast<unsigned char>(next));
        bool has_signed_digits = (next == '+' || next == '-') &&
                                 std::isdigit(static_cast<unsigned char>(after_sign));

        if (has_digits || has_signed_digits) {
            is_float = true;
            cursor_.advance(); // consume 'e' or 'E'

            if ( peekChar() == '+' || peekChar() == '-' ) {
                cursor_.advance(); // consume '+' or '-'
            }

            while (std::isdigit(static_cast<unsigned char>(peekChar()))) {
                cursor_.advance();
            }
        }
    }

    const char *number_start =
        src_.data() + (start.cursor_ - src_.begin());
    const char *number_end =
        src_.data() + (cursor_.cursor_ - src_.begin());

    if ( is_float ) {
        double value = 0;
        auto [end, ec] = std::from_chars(number_start, number_end, value);
        if (ec != std::errc{} || end != number_end) {
            return Token(Token::ERROR, start, cursor_, "Invalid numeric literal");
        }
        return Token(Token::FLOAT, start, cursor_, value);
    } else {
        int64_t value = 0;
        auto [end, ec] = std::from_chars(number_start, number_end, value);
        if (ec != std::errc{} || end != number_end) {
            return Token(Token::ERROR, start, cursor_, "Invalid numeric literal");
        }
        return Token(Token::INTEGER, start, cursor_, value);
    }
    
}

Token Tokenizer::scanName(char c, const Cursor &start) {
    std::string name ;
    name += c ;

    while ( cursor_ ) {
        char c = *cursor_ ;
   
        if ( std::isalpha(static_cast<unsigned char>(c)) || c == '_' ) {
            name.push_back(c) ;
            cursor_.advance() ;
        }
        else break ;
    }
    if (name == "true") return Token(Token::BOOLEAN, start, cursor_, true);
    if (name == "false") return Token(Token::BOOLEAN, start, cursor_, false);
    if (name == "in") return Token(Token::IN, start, cursor_);
    if ( name.empty() ) return Token(Token::ERROR, start, cursor_) ;
    else return Token(Token::NAME, start, cursor_, name);
}


bool Tokenizer::decodeUnicode(uint &cp)
{
    int unicode = 0 ;

    for( uint i=0 ; i<4 ; i++ ) {
        if ( !cursor_ ) return false ;
        char c = *cursor_++ ;
        unicode *= 16 ;
        if ( c >= '0' && c <= '9')
            unicode += c - '0';
        else if (c >= 'a' && c <= 'f')
            unicode += c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            unicode += c - 'A' + 10;
        else
            return false ;
    }

    cp = static_cast<unsigned int>(unicode);
    return true;
}

static std::string unicodeToUTF8(unsigned int cp) {
    std::string result ;

    if ( cp <= 0x7f ) {
        result.resize(1);
        result[0] = static_cast<char>(cp);
    } else if ( cp <= 0x7FF ) {
        result.resize(2);
        result[1] = static_cast<char>(0x80 | (0x3f & cp));
        result[0] = static_cast<char>(0xC0 | (0x1f & (cp >> 6)));
    } else if ( cp <= 0xFFFF ) {
        result.resize(3);
        result[2] = static_cast<char>(0x80 | (0x3f & cp));
        result[1] = static_cast<char>(0x80 | (0x3f & (cp >> 6)));
        result[0] = static_cast<char>(0xE0 | (0xf & (cp >> 12)));
    } else if ( cp <= 0x10FFFF ) {
        result.resize(4);
        result[3] = static_cast<char>(0x80 | (0x3f & cp));
        result[2] = static_cast<char>(0x80 | (0x3f & (cp >> 6)));
        result[1] = static_cast<char>(0x80 | (0x3f & (cp >> 12)));
        result[0] = static_cast<char>(0xF0 | (0x7 & (cp >> 18)));
    }

    return result;
}

Token Tokenizer::scanString(const Cursor &start) {
    std::string res ;

    while (cursor_) {
        char c = *cursor_++;

        if (c == '\n' || c == '\r' || c == '\t' ) {
            return Token(Token::ERROR, start, cursor_, "Invalid character in string literal");
        }

        if ( c == '\'') {
            return Token(Token::STRING, start, cursor_, res);
        }
        else if ( c == '\\' ) {
            if ( !cursor_ )  
                throwException("End of file while parsing string literal", start);
              
            char escape = *cursor_++ ;

            switch (escape) {
            case '"':
                res += '"'; break ;
            case '\'':
                res += '\''; break ;
            case '/':
                res += '/'; break ;
            case '\\':
                res += '\\'; break;
            case 'b':
                res += '\b'; break ;
            case 'f':
                res += '\f'; break ;
            case 'n':
                res += '\n'; break ;
            case 'r':
                res += '\r'; break ;
            case 't':
                res += '\t'; break ;
            case 'u': {
                unsigned int cp ;
                if ( !decodeUnicode(cp) ) throwException("Error while decoding unicode code point", cursor_) ;
                res += unicodeToUTF8(cp);
            } break;
            default:
                throwException("Invalid character found while decoding string literal", cursor_) ;
            }

        } else {
            res += c;
        }
        
    }

    return Token(Token::ERROR, start, cursor_);
}

const Token& Tokenizer::peek(size_t lookahead) {
    while (lookahead_.size() <= lookahead) {
        lookahead_.push_back(scan());
    }
    return lookahead_[lookahead];
}

bool Tokenizer::match(Token::Type type) {
    if (peek().type_ != type) return false;
    next();
    return true;
}

bool Tokenizer::expect(Token::Type type) {
    return match(type);
}

bool Tokenizer::expect(Token::Type type, Token &token) {
    if (peek().type_ != type) return false;
    token = next();
    return true;
}

Token Tokenizer::next() {
    if ( !lookahead_.empty() ) {
        Token tok = lookahead_.front();
        lookahead_.pop_front();
        return tok;
    }

    return scan();
}

bool Tokenizer::hasNext() {
    return peek().type_ != Token::END;
}

Token Tokenizer::scan() {
    skipSpace();

    Cursor start(cursor_) ;

    if ( !cursor_ ) return Token(Token::END, start, cursor_) ;

    char c = *cursor_++;

    switch (c) {
        case '(': return Token(Token::LPAREN, start, cursor_);
        case ')': return Token(Token::RPAREN, start, cursor_);
        case '[': return Token(Token::LBRACKET, start, cursor_);
        case ']': return Token(Token::RBRACKET, start, cursor_);
        case '+': return Token(Token::PLUS, start, cursor_);
        case '-': return Token(Token::MINUS, start, cursor_);
        case '*': return Token(Token::MULT, start, cursor_);
        case '^': return Token(Token::POWER, start, cursor_);
      
        case '/': { 
            if ( peekChar() == '*' ) {
                cursor_.advance();
                cursor_.advance();
                eatComment(start) ; 
                return scan() ;
            } else 
                return Token(Token::DIV, start, cursor_);
        }
        case '%': return Token(Token::MOD, start, cursor_);

        case '!': 
            return Token(matchChar('=') ? Token::NOT_EQUALS : Token::NOT, start, cursor_) ;

        case '<': 
            return Token(matchChar('=') ? Token::LESS_OR_EQUAL : Token::LESS, start, cursor_) ;
        
        case '>': 
            return Token(matchChar('=') ? Token::GREATER_OR_EQUAL : Token::GREATER, start, cursor_) ;
        
        case '=': 
            return Token(matchChar('=') ? Token::EQUALS : Token::ASSIGN, start, cursor_) ;
    
        case '@':
            return Token(Token::AT, start, cursor_) ;
        case ',':
            return Token(Token::COMMA, start, cursor_);
        case '?':
            return Token(Token::QUESTION, start, cursor_);
        case ':':
            return Token(Token::COLON, start, cursor_);
        case '~':
            return Token(Token::TILDE, start, cursor_);
        case '&':
            return matchChar('&') ? Token(Token::AND, start, cursor_)
                                  : Token(Token::ERROR, start, cursor_, "Expected '&'");
        case '|':
            return matchChar('|') ? Token(Token::OR, start, cursor_)
                                  : Token(Token::ERROR, start, cursor_, "Expected '|'");
    }

    if (std::isdigit(static_cast<unsigned char>(c))) {
        return scanNumber(start);
    }

    
    if ( std::isalpha(static_cast<unsigned char>(c)) || c == '_' ) {
        return scanName(c, start);
    }

    if ( c == '\'' )
        return scanString(start);

    return Token(Token::ERROR, start, cursor_, "Invalid token");
}

void Tokenizer::throwException(const std::string &msg, const Cursor &cursor) {
     throw ParseException(msg, cursor.line_, cursor.column_) ;
}