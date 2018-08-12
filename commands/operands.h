#pragma once
#include <app_utils/command.hpp>
#include <CVLight/cv_light.h>

namespace pl
{
namespace cmd
{

struct ImgOperand : public au::Operand
{
    napalm::Img * d_img = nullptr;
};

}
}
