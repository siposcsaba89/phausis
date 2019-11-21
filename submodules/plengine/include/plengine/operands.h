#pragma once
#include <app_utils/command.hpp>
#include <CVLight/cv_light.h>

namespace pl
{
namespace cmd
{

struct ImgOperand : public au::Operand
{
    std::unique_ptr<napalm::Img> d_img = nullptr;
};

struct BufferOperand : public au::Operand
{
    std::unique_ptr<napalm::Buffer> d_buff = nullptr;
};


}
}
