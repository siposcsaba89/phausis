#include <xmp_rating.h>

#include <charconv>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <expat.h>
#include <core/mark.h>

namespace core
{
namespace
{
constexpr char SEPARATOR = '|';
constexpr std::string_view RDF = "http://www.w3.org/1999/02/22-rdf-syntax-ns#|RDF";
constexpr std::string_view DESCRIPTION = "http://www.w3.org/1999/02/22-rdf-syntax-ns#|Description";
constexpr std::string_view RATING = "http://ns.adobe.com/xap/1.0/|Rating";
constexpr size_t LONGEST_VALUE = 32;

std::optional<int> toRating(std::string_view text)
{
    constexpr std::string_view SPACES = " \t\r\n";
    const size_t first = text.find_first_not_of(SPACES);
    if (first == std::string_view::npos)
        return std::nullopt;
    text = text.substr(first, text.find_last_not_of(SPACES) - first + 1);
    double value = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || !(value >= -1.0 && value <= Mark::MAX_RATING) ||
        value != int(value))
        return std::nullopt;
    return int(value);
}

/// Only properties of the photo itself count. Those of pictures it was made from are nested deeper.
class RatingReader
{
public:
    explicit RatingReader(XML_Parser parser) : m_parser(parser)
    {
        m_text.reserve(LONGEST_VALUE + 1);
        XML_SetUserData(parser, this);
        XML_SetElementHandler(parser,
            [](void * reader, const char * name, const char ** attributes) { static_cast<RatingReader *>(reader)->start(name, attributes); },
            [](void * reader, const char *) { static_cast<RatingReader *>(reader)->end(); });
        XML_SetCharacterDataHandler(parser, [](void * reader, const char * text, int size) {
            static_cast<RatingReader *>(reader)->add({text, size_t(size)});
        });
        // XMP has no DTD, and entities are declared only there
        XML_SetStartDoctypeDeclHandler(parser, [](void * reader, const char *, const char *, const char *, int) {
            XML_StopParser(static_cast<RatingReader *>(reader)->m_parser, XML_FALSE);
        });
    }

    std::optional<int> rating() const { return m_rating; }
private:
    void start(std::string_view name, const char ** attributes)
    {
        ++m_depth;
        if (m_rdf_depth == 0)
        {
            if (name == RDF)
                m_rdf_depth = m_depth;
        }
        else if (m_depth == m_rdf_depth + 1)
        {
            m_is_in_description = name == DESCRIPTION;
            for (; m_is_in_description && *attributes; attributes += 2)
                if (attributes[0] == RATING)
                    note(attributes[1]);
        }
        else if (m_depth == m_rdf_depth + 2 && m_is_in_description && name == RATING)
        {
            m_is_in_rating = true;
            m_text.clear();
        }
    }
    void end()
    {
        if (m_is_in_rating && m_depth == m_rdf_depth + 2)
        {
            note(m_text);
            m_is_in_rating = false;
        }
        if (m_depth == m_rdf_depth)
            m_rdf_depth = 0;
        --m_depth;
    }
    void add(std::string_view text)
    {
        if (m_is_in_rating && m_depth == m_rdf_depth + 2)
            m_text += text.substr(0, LONGEST_VALUE + 1 - m_text.size());
    }
    void note(std::string_view value)
    {
        if (!m_rating && value.size() <= LONGEST_VALUE)
            m_rating = toRating(value);
    }

    XML_Parser m_parser;
    int m_depth = 0;
    int m_rdf_depth = 0; /// 0 outside
    bool m_is_in_description = false;
    bool m_is_in_rating = false;
    std::string m_text;
    std::optional<int> m_rating;
};
}

model::Result<std::optional<int>> readXmpRating(std::string_view file)
{
    if (file.size() > size_t(std::numeric_limits<int>::max()))
        return std::unexpected(model::Error{model::ErrorCode::Corrupt, "the file is too large"});
    const std::unique_ptr<std::remove_pointer_t<XML_Parser>, decltype(&XML_ParserFree)> parser(
        XML_ParserCreateNS(nullptr, SEPARATOR), XML_ParserFree);
    if (!parser)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "there is not enough memory"});
    RatingReader reader(parser.get());
    if (XML_Parse(parser.get(), file.data(), int(file.size()), XML_TRUE) != XML_STATUS_OK)
        return std::unexpected(model::Error{model::ErrorCode::Corrupt,
            XML_ErrorString(XML_GetErrorCode(parser.get()))});
    return reader.rating();
}
}
