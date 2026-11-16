#ifndef slic3r_PrintingAPI_Server_hpp_
#define slic3r_PrintingAPI_Server_hpp_

#include <atomic>
#include <memory>
#include <string>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

struct ServerConfig
{
    bool        enabled{false};
    std::string bind{"127.0.0.1"};
    int         port{13131}; // not 13130 — reserved by stock orcaslicer_mcp_plugin
    std::string token;
};

// Boost.Beast localhost HTTP server for PrintingAPI.
class Server
{
public:
    Server();
    ~Server();

    void start(const ServerConfig &cfg);
    void stop();
    bool running() const { return m_running.load(); }

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    std::atomic<bool>     m_running{false};
};

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
