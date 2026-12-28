#include <system/collation.h>

#include <array>
#include <memory>
#include <mutex>
#include <vector>
#include <unicode/ucol.h>
#include <unicode/uloc.h>
#include <unicode/ustring.h>

namespace desktop::system
{
namespace
{
struct Closer
{
    void operator()(UCollator * collator) const { ucol_close(collator); }
};

std::unique_ptr<UCollator, Closer> openCollator()
{
    // An app has the language of the user. A program started over the cable has this one, which sorts by bytes.
    const std::string_view language = uloc_getDefault();
    UErrorCode error = U_ZERO_ERROR;
    std::unique_ptr<UCollator, Closer> collator(ucol_open(language == "en_US_POSIX" ? "" : language.data(), &error));
    if (U_FAILURE(error))
        return nullptr;
    ucol_setStrength(collator.get(), UCOL_SECONDARY);
    return collator;
}
}

std::string collationKey(std::string_view text)
{
    static std::mutex mutex;
    static const std::unique_ptr<UCollator, Closer> collator = openCollator();
    std::vector<UChar> wide(text.size() + 1);
    int32_t length = 0;
    UErrorCode error = U_ZERO_ERROR;
    u_strFromUTF8WithSub(wide.data(), int32_t(wide.size()), &length, text.data(), int32_t(text.size()), 0xFFFD, nullptr, &error);
    if (!collator || U_FAILURE(error))
        return std::string(text);
    const std::lock_guard lock(mutex);
    std::string key(text.size() * 4 + 16, '\0');
    const auto make = [&] {
        return ucol_getSortKey(collator.get(), wide.data(), length, reinterpret_cast<uint8_t *>(key.data()), int32_t(key.size()));
    };
    const int32_t size = make();
    const bool was_too_long = size > int32_t(key.size());
    key.resize(size_t(size));
    if (was_too_long)
        make();
    return key;
}
}
