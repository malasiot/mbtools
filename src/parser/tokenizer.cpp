#include "tokenizer.hpp"

#include <charconv>

bool Tokenizer::matchChar(char c) {
    if ( !cursor_ || *cursor_ != c ) 
        return false ;
    cursor_.advance(); // Consumes the char and updates line_/column_
    return true;
}

char Tokenizer::peekChar(size_t offset) const noexcept {
    if ( cursor_.cursor_ + offset >= cursor_.end_ ) return 0 ;
    else return *(cursor_.cursor_ + offset) ;
}


void Tokenizer::skipSpace() {
    while ( cursor_ ) {
        char c = *cursor_ ;
        if ( isspace(c) ) ++cursor_ ;
        else return ;
    }
}

void Tokenizer::eatComment(const Cursor &start)
{
    if ( *cursor_ != '*' ) return ;

    while ( cursor_ ) {
        if ( peekChar(0) == '*' && peekChar(1) == '/') {
            cursor_.advance() ;
            cursor_.advance() ;
            return ;
        }
    }

    throwException("unclosed comment", start) ;
}

Token Tokenizer::scanNumber(const Cursor &start) {
    bool is_float = false;

    // 1. Consume leading integer digits
    while ( std::isdigit(static_cast<unsigned char>(*cursor_))) {
        cursor_.advance() ;
    }

    if ( *cursor_ == '.' && std::isdigit(static_cast<unsigned char>(peekChar(1)))) {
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

    Token::Type kind = is_float ? Token::FLOAT : Token::INTEGER;
    if ( is_float ) {
        double value = 0;
        auto [ptr, ec] = std::from_chars(&*cursor_.cursor_, &*cursor_.end_, value); // guard empty first
        return Token(Token::FLOAT, start, cursor_, value);
    } else {
        int64_t value = 0;
        auto [ptr, ec] = std::from_chars(&*cursor_.cursor_, &*cursor_.end_, value); // guard empty first
        return Token(Token::INTEGER, start, cursor_, value);
    }
    
}

Token Tokenizer::scanName(const Cursor &start) {
    std::string name ;
    while ( cursor_ ) {
        char c = *cursor_ ;
        if ( std::isalpha(c) || c == '_' ) name += c ;
    }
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
    cursor_.advance() ;
    while (cursor_) {
        char c = *cursor_++;

        if ( c == '\'') {
            return Token(Token::STRING, start, cursor_);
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

    return Token(Token::STRING, start, cursor_, res);
}

Token Tokenizer::next() {
     // If peek() was called earlier, consume the buffered token first
    if ( !lookahead_.empty() ) {
        Token tok = lookahead_.front();
        lookahead_.pop_front();
        return tok;
    }

    return scan();
}

Token Tokenizer::scan() {
    skipSpace();

    Cursor start(cursor_) ;

    if ( !cursor_ ) return Token(Token::END, start, cursor_) ;

    char c = *cursor_++;

    switch (c) {
        case '(': return Token(Token::LPAREN, start, cursor_);
        case ')': return Token(Token::RPAREN, start, cursor_);
        case '+': return Token(Token::PLUS, start, cursor_);
        case '-': return Token(Token::MINUS, start, cursor_);
      
        case '/': { 
            if ( *cursor_ == '*' ) { 
                ++cursor_ ;
                eatComment(start) ; 
                return scan() ;
            } else 
                return Token(Token::DIV, start, cursor_);
        }
        case '%': return Token(Token::MOD, start, cursor_);

        case '<': 
            return Token(matchChar('=') ? Token::LESS_OR_EQUAL : Token::LESS, start, cursor_) ;
        
        case '>': 
            return Token(matchChar('=') ? Token::GREATER_OR_EQUAL : Token::GREATER, start, cursor_) ;
        
        case '=': 
            return Token(matchChar('=') ? Token::EQUALS : Token::ASSIGN, start, cursor_) ;
    
        case '@':
            return Token(Token::AT, start, cursor_) ;
    
    }

    if (std::isdigit(static_cast<unsigned char>(c))) {
        return scanNumber(start);
    }

    if ( std::isalpha(c) || c == '_' ) {
        return scanName(start);
    }

    if ( c == '\'' )
        return scanString(start);

#if 0

    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
        return scan_identifier_or_keyword(start_loc);
    }

    if (c == '"') {
        return scan_string(start_loc);
    }
#endif
    // Unrecognized character: return Invalid token so parser can recover
    return Token(Token::ERROR, start, cursor_);
}

void Tokenizer::throwException(const std::string &msg, const Cursor &cursor) {
     throw ParseException(msg, cursor.line_, cursor.column_) ;
}