#pragma once
#include <app_utils/command.hpp>
#include <CVLight/tone_mapping.h>
#include "operands.h"

namespace pl
{
namespace cmd
{
class ToneMapping : public au::Command
{
public:
    struct Params
    {
        float tone_exposure;
        std::unique_ptr<napalm::Img> d_tone_mapping_table;
        std::unique_ptr<napalm::Buffer> d_Final_RGB; /// from adobe RGB to final RGB color transformation
        void reset();
    };
public:
    ToneMapping(Params && p, napalm::Context & ctx);
    ToneMapping(const ToneMapping & o) = delete;
    ToneMapping & operator =(const ToneMapping & o) = delete;
    ToneMapping(napalm::Context & ctx);
    virtual ~ToneMapping();
    
    Params & getParams();
    virtual void execute();
    virtual void undo();
private:
    std::unique_ptr<cvl::ToneMapping> m_tone_mapping;
    Params m_params;
};

}
} 