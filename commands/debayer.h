#pragma once
#include <app_utils/command.hpp>

namespace pl
{
namespace cmd
{

class Debayer : public au::Command
{
public:
    Debayer();
    virtual ~Debayer();
    virtual void execute(std::vector<au::Operand*> operands);
    virtual void undo();
private:
};

}
}