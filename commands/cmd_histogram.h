#pragma once
#include <app_utils/command.hpp>
#include <CVLight/histogram.h>
#include "operands.h"

namespace pl
{
namespace cmd
{
class Histogram : public au::Command
{
public:
    struct Params
    {
    };
public:
    Histogram(Params && p, napalm::Context & ctx);
    Histogram(const Histogram & o) = delete;
    Histogram & operator =(const Histogram & o) = delete;
    Histogram(napalm::Context & ctx);
    virtual ~Histogram();
    napalm::Buffer * getHistogram();
    Params & getParams();
    virtual void execute();
    virtual void undo();
private:
    std::unique_ptr<cvl::Histogram> m_histogram;
    Params m_params;
};

}
} 