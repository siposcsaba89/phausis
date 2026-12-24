#include "formats.h"

namespace rawdecode
{

std::unique_ptr<Format> openArw(Reader & reader, Info & info);
std::unique_ptr<Format> openCr2(Reader & reader, Info & info);
std::unique_ptr<Format> openCr3(Reader & reader, Info & info);
std::unique_ptr<Format> openNef(Reader & reader, Info & info);
std::unique_ptr<Format> openOrf(Reader & reader, Info & info);
std::unique_ptr<Format> openPef(Reader & reader, Info & info);
std::unique_ptr<Format> openRaf(Reader & reader, Info & info);
std::unique_ptr<Format> openRw2(Reader & reader, Info & info);

std::span<const FormatType> formatTypes()
{
    static const FormatType types[] = {
        {".orf .ori", openOrf},
        {".cr2", openCr2},
        {".cr3", openCr3},
        {".nef", openNef},
        {".arw", openArw},
        {".pef", openPef},
        {".raf", openRaf},
        {".rw2 .rwl", openRw2},
    };
    return types;
}

}
