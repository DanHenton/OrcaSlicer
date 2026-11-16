#include "Server.hpp"

#include "Controller.hpp"

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/log/trivial.hpp>
#include <boost/thread.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

namespace beast = boost::beast;
namespace http  = beast::http;
namespace net   = boost::asio;
using tcp       = net::ip::tcp;

namespace Slic3r { namespace GUI { namespace PrintingAPI {

struct Server::Impl
{
    ServerConfig                       cfg;
    std::unique_ptr<net::io_context>   ioc;
    std::unique_ptr<tcp::acceptor>     acceptor;
    std::unique_ptr<boost::thread>     thread;
    std::atomic<bool>                 stopping{false};
};

namespace {

class Session : public std::enable_shared_from_this<Session>
{
public:
    Session(tcp::socket socket, std::string token)
        : m_stream(std::move(socket)), m_token(std::move(token))
    {}

    void run() { do_read(); }

private:
    void do_read()
    {
        m_stream.expires_after(std::chrono::seconds(15));
        m_parser.emplace();
        m_parser->body_limit(4 * 1024 * 1024);
        http::async_read(m_stream, m_buffer, *m_parser,
            [self = shared_from_this()](beast::error_code ec, std::size_t) {
                if (ec)
                    return;
                self->handle();
            });
    }

    void handle()
    {
        auto &req = m_parser->get();
        auto  tok_sv = req["X-Api-Token"];
        std::string presented(tok_sv.begin(), tok_sv.end());

        Response r;
        if (presented != m_token) {
            r = {401, {{"error", "unauthorized"}}};
        } else {
            Request rq;
            rq.method = std::string(req.method_string());
            rq.target = std::string(req.target());
            rq.body   = req.body();
            r         = Controller::handle(rq);
        }

        auto res = std::make_shared<http::response<http::string_body>>();
        res->version(req.version());
        res->result(static_cast<http::status>(r.status));
        res->set(http::field::server, "PrintingAPI");
        res->keep_alive(false);
        if (r.raw_body) {
            res->set(http::field::content_type, r.raw_content_type);
            res->body() = *r.raw_body;
        } else {
            res->set(http::field::content_type, "application/json");
            res->body() = r.body.dump();
        }
        res->prepare_payload();
        http::async_write(m_stream, *res,
            [self = shared_from_this(), res](beast::error_code, std::size_t) {
                beast::error_code ec;
                self->m_stream.socket().shutdown(tcp::socket::shutdown_both, ec);
            });
    }

    beast::tcp_stream                               m_stream;
    beast::flat_buffer                              m_buffer;
    std::optional<http::request_parser<http::string_body>> m_parser;
    std::string                                     m_token;
};

} // namespace

Server::Server() : m_impl(std::make_unique<Impl>()) {}
Server::~Server() { stop(); }

void Server::start(const ServerConfig &cfg)
{
    stop();
    if (!cfg.enabled || cfg.token.empty())
        return;
    m_impl->cfg      = cfg;
    m_impl->stopping = false;
    m_impl->ioc      = std::make_unique<net::io_context>();
    auto addr        = net::ip::make_address(cfg.bind);
    m_impl->acceptor = std::make_unique<tcp::acceptor>(*m_impl->ioc, tcp::endpoint{addr, static_cast<unsigned short>(cfg.port)});
    m_impl->acceptor->listen();
    m_running = true;

    auto do_accept = std::make_shared<std::function<void()>>();
    *do_accept     = [this, do_accept]() {
        m_impl->acceptor->async_accept([this, do_accept](beast::error_code ec, tcp::socket socket) {
            if (!ec && !m_impl->stopping)
                std::make_shared<Session>(std::move(socket), m_impl->cfg.token)->run();
            if (!m_impl->stopping)
                (*do_accept)();
        });
    };
    (*do_accept)();

    m_impl->thread = std::make_unique<boost::thread>([this]() {
        BOOST_LOG_TRIVIAL(info) << "PrintingAPI listening on " << m_impl->cfg.bind << ":" << m_impl->cfg.port;
        m_impl->ioc->run();
    });
}

void Server::stop()
{
    if (!m_impl)
        return;
    m_impl->stopping = true;
    m_running        = false;
    if (m_impl->ioc)
        m_impl->ioc->stop();
    if (m_impl->thread && m_impl->thread->joinable())
        m_impl->thread->join();
    m_impl->thread.reset();
    m_impl->acceptor.reset();
    m_impl->ioc.reset();
}

}}} // namespace Slic3r::GUI::PrintingAPI
