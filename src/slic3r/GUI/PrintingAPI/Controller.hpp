#ifndef slic3r_PrintingAPI_Controller_hpp_
#define slic3r_PrintingAPI_Controller_hpp_

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

struct Request
{
    std::string method;
    std::string target;
    std::string body;
};

struct Response
{
    int                        status{200};
    nlohmann::json             body{nlohmann::json::object()};
    std::optional<std::string> raw_body;
    std::string                raw_content_type{"application/octet-stream"};
};

class Controller
{
public:
    static Response handle(const Request &req);
};

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
