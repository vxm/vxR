#pragma once
#include "CrowdSimulation.h"
#include <cstdio>
#include <filesystem>

namespace studio {

// One writer per lab window, called on the UI thread. Log observed frames
// (including rewinds) and recipe changes without retaining a frame history.
class LabLog {
public:
    LabLog(const std::filesystem::path &folder,bool crowd) noexcept;
    ~LabLog();
    LabLog(const LabLog &)=delete;
    LabLog &operator=(const LabLog &)=delete;

    bool ok() const noexcept { return file_!=nullptr; }
    const std::filesystem::path &path() const noexcept { return path_; }
    void crowd(const CrowdSettings &,CrowdPolicy bPolicy,
               const InstanceSnapshot &aFrame,const CrowdSimulation &a,
               const InstanceSnapshot &bFrame,const CrowdSimulation &b,
               std::size_t selected,const std::string &event,const std::string &planLog={}) noexcept;
    void particles(const ParticleEmitter &,const InstanceSnapshot &,const std::string &event) noexcept;
    void note(const std::string &event,const std::string &detail) noexcept;

private:
    std::filesystem::path path_;
    std::FILE *file_=nullptr;
    std::size_t bytes_=0,revision_=0,loggedChoices_=0;
    std::string recipe_;
    void close() noexcept;
    void write(const std::string &line) noexcept;
    void recipe(std::string fields);
};

} // namespace studio
