#pragma once

#include <memory>
#include <model/analysis.h>

namespace analysis
{
/// Works on the raw samples, on the CPU. Several threads can use one object if they can use the source.
class PhotoAnalysis : public model::Analysis
{
public:
    explicit PhotoAnalysis(std::shared_ptr<model::PhotoSource> source);

    model::Result<model::PhotoFacts> analyse(const model::PhotoId & photo) override;
private:
    std::shared_ptr<model::PhotoSource> m_source;
};
}
