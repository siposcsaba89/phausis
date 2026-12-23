#include "system/collation.h"

#include <locale>
#include <stdexcept>

namespace desktop::system
{
std::string collationKey(std::string_view text)
{
    static const std::locale locale = [] {
        try
        {
            return std::locale("");
        }
        catch (const std::runtime_error &)
        {
            return std::locale::classic();
        }
    }();
    return std::use_facet<std::collate<char>>(locale).transform(text.data(), text.data() + text.size());
}
}
