#include <event2/buffer.h>
#include <event2/bufferevent.h>
#include <event2/dns.h>
#include <event2/event.h>
#include <event2/http.h>
#include <event2/keyvalq_struct.h>
#include <event2/util.h>
#include <yyjson.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#else
#include <sys/socket.h>
#endif
#include "documents.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <list>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Buffer = std::unique_ptr<evbuffer, decltype(&evbuffer_free)>;
using Uri = std::unique_ptr<evhttp_uri, decltype(&evhttp_uri_free)>;
using JsonDoc = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
constexpr std::string_view api = "/api/v1/";
constexpr std::size_t mib = 1024 * 1024;
constexpr unsigned methods = EVHTTP_REQ_GET | EVHTTP_REQ_POST | EVHTTP_REQ_PUT |
    EVHTTP_REQ_PATCH | EVHTTP_REQ_DELETE | EVHTTP_REQ_OPTIONS | EVHTTP_REQ_HEAD;
constexpr std::string_view no_extension = "no browser extension connected (SSE)";
constexpr std::string_view upstream_error = "worker proxy upstream unavailable";

std::string_view view(const char* value) { return value ? value : ""; }

std::string_view trim(std::string_view value) {
    constexpr auto whitespace = " \t\r\n\f\v";
    const auto first = value.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

std::string_view trim_text(std::string_view value) {
    // Match Python str.strip() for UTF-8 API parameters and callback fields.
    constexpr std::string_view whitespace[] = {
        "\x1c", "\x1d", "\x1e", "\x1f", u8"\u0085", u8"\u00a0", u8"\u1680",
        u8"\u2000", u8"\u2001", u8"\u2002", u8"\u2003", u8"\u2004", u8"\u2005",
        u8"\u2006", u8"\u2007", u8"\u2008", u8"\u2009", u8"\u200a", u8"\u2028",
        u8"\u2029", u8"\u202f", u8"\u205f", u8"\u3000",
    };
    for (;;) {
        value = trim(value);
        const auto* next = std::find_if(std::begin(whitespace), std::end(whitespace), [&](auto space) {
            return value.substr(0, space.size()) == space;
        });
        if (next == std::end(whitespace)) break;
        do { value.remove_prefix(next->size()); } while (value.substr(0, next->size()) == *next);
    }
    for (;;) {
        value = trim(value);
        const auto ends_with = [&](auto space) {
            return value.size() >= space.size() && value.substr(value.size() - space.size()) == space;
        };
        const auto* next = std::find_if(std::begin(whitespace), std::end(whitespace), ends_with);
        if (next == std::end(whitespace)) break;
        do { value.remove_suffix(next->size()); } while (ends_with(*next));
    }
    return value;
}

std::string lowercase(std::string_view value) {
    std::string result(value);
    for (auto& ch : result) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return result;
}

std::string decoded(std::string_view value, bool plus_is_space = false) {
    const std::string encoded(value);
    std::size_t size = 0;
    std::unique_ptr<char, decltype(&std::free)> data(
        evhttp_uridecode(encoded.c_str(), plus_is_space, &size), std::free);
    return data ? std::string(data.get(), size) : std::string{};
}

std::string query_value(std::string_view query, std::string_view key) {
    std::string result;
    while (!query.empty()) {
        const auto separator = query.find('&');
        const auto pair = query.substr(0, separator);
        const auto equals = pair.find('=');
        if (decoded(pair.substr(0, equals), true) == key)
            result = equals == std::string_view::npos ? "" : decoded(pair.substr(equals + 1), true);
        if (separator == std::string_view::npos) break;
        query.remove_prefix(separator + 1);
    }
    return result;
}

std::string_view header(const evkeyvalq* headers, const char* name) {
    return view(evhttp_find_header(headers, name));
}

void copy_proxy_headers(evkeyvalq* destination, const evkeyvalq* source) {
    std::string connection_options;
    for (auto* item = source->tqh_first; item; item = item->next.tqe_next) {
        if (lowercase(item->key) == "connection") {
            connection_options += item->value;
            connection_options += ',';
        }
    }
    for (auto* item = source->tqh_first; item; item = item->next.tqe_next) {
        const auto key = lowercase(item->key);
        if (key == "connection" || key == "keep-alive" || key == "proxy-connection" ||
            key == "proxy-authenticate" || key == "proxy-authorization" || key == "te" ||
            key == "trailer" || key == "transfer-encoding" || key == "upgrade" ||
            key == "host" || key == "content-length" || key == "expect") continue;
        auto options = std::string_view(connection_options);
        while (!options.empty()) {
            const auto comma = options.find(',');
            if (lowercase(trim(options.substr(0, comma))) == key) break;
            if (comma == std::string_view::npos) break;
            options.remove_prefix(comma + 1);
        }
        if (options.empty()) evhttp_add_header(destination, item->key, item->value);
    }
}

struct Json {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc{yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free};
    yyjson_mut_val* root = yyjson_mut_obj(doc.get());

    Json() { yyjson_mut_doc_set_root(doc.get(), root); }
    void str(const char* key, std::string_view value) {
        yyjson_mut_obj_add_strncpy(doc.get(), root, key, value.empty() ? "" : value.data(), value.size());
    }
    void boolean(const char* key, bool value) { yyjson_mut_obj_add_bool(doc.get(), root, key, value); }
    void number(const char* key, std::size_t value) { yyjson_mut_obj_add_uint(doc.get(), root, key, value); }
    void null(const char* key) { yyjson_mut_obj_add_null(doc.get(), root, key); }
    void copy(const char* key, yyjson_val* value) {
        if (!value) return null(key);
        yyjson_mut_obj_add_val(doc.get(), root, key, yyjson_val_mut_copy(doc.get(), value));
    }
    void empty_container(const char* key, bool array) {
        yyjson_mut_obj_add_val(doc.get(), root, key,
            array ? yyjson_mut_arr(doc.get()) : yyjson_mut_obj(doc.get()));
    }
    std::string serialize() const {
        std::size_t size = 0;
        std::unique_ptr<char, decltype(&std::free)> bytes(yyjson_mut_write(doc.get(), 0, &size), std::free);
        return bytes ? std::string(bytes.get(), size) : "{}";
    }
};

std::string_view string_value(yyjson_val* val) {
    return yyjson_is_str(val) ? std::string_view(yyjson_get_str(val), yyjson_get_len(val)) : std::string_view{};
}

void reply(evhttp_request* request, int code, std::string_view payload, const char* type = "application/json") {
    if (type) evhttp_add_header(evhttp_request_get_output_headers(request), "Content-Type", type);
    Buffer buffer(evbuffer_new(), evbuffer_free);
    if (!payload.empty()) evbuffer_add(buffer.get(), payload.data(), payload.size());
    evhttp_send_reply(request, code, nullptr, buffer.get());
}

void error(evhttp_request* request, int code, std::string_view detail) {
    Json json;
    json.str("detail", detail);
    reply(request, code, json.serialize());
}

class BodyValidation {
public:
    explicit BodyValidation(evhttp_request* request) {
        auto* buffer = evhttp_request_get_input_buffer(request);
        const auto size = evbuffer_get_length(buffer);
        const auto* data = reinterpret_cast<const char*>(evbuffer_pullup(buffer, -1));
        yyjson_read_err parse_error{};
        if (size && data) {
            document_.reset(yyjson_read_opts(const_cast<char*>(data), size, YYJSON_READ_BIGNUM_AS_RAW,
                                            nullptr, &parse_error));
        }
        root = yyjson_doc_get_root(document_.get());
        if (size && !root) {
            auto* issue = add("json_invalid", "JSON decode error", nullptr, parse_error.pos, nullptr);
            yyjson_mut_obj_remove_key(issue, "input");
            yyjson_mut_obj_add_obj(details_.doc.get(), issue, "input");
            auto* context = yyjson_mut_obj_add_obj(details_.doc.get(), issue, "ctx");
            yyjson_mut_obj_add_strcpy(details_.doc.get(), context, "error",
                                    parse_error.msg ? parse_error.msg : "Expecting value");
        } else if (!root || yyjson_is_null(root)) {
            missing({}, nullptr);
        } else if (!yyjson_is_obj(root)) {
            add("model_attributes_type", "Input should be a valid dictionary or object to extract fields from",
                {}, {}, root);
        }
    }

    enum class Type { string, nullable_string, dictionary, strings };

    void field(const char* name, Type type, bool required = false) {
        auto* value = yyjson_obj_get(root, name);
        if (!value) {
            if (required) missing(name, root);
            return;
        }
        if (yyjson_is_null(value) && type != Type::string) return;
        switch (type) {
        case Type::string:
        case Type::nullable_string:
            if (!yyjson_is_str(value)) string_error(name, {}, value);
            break;
        case Type::dictionary:
            if (!yyjson_is_obj(value))
                add("dict_type", "Input should be a valid dictionary", name, {}, value);
            break;
        case Type::strings:
            if (!yyjson_is_arr(value)) {
                add("list_type", "Input should be a valid list", name, {}, value);
                break;
            }
            std::size_t index, size;
            yyjson_val* item;
            yyjson_arr_foreach(value, index, size, item) {
                if (!yyjson_is_str(item)) string_error(name, index, item);
            }
            break;
        }
    }

    bool boolean(const char* name) {
        auto* value = yyjson_obj_get(root, name);
        if (!value) {
            missing(name, root);
            return false;
        }
        if (yyjson_is_bool(value)) return yyjson_get_bool(value);
        if (yyjson_is_num(value)) {
            const auto number = yyjson_get_num(value);
            if (number == 0 || number == 1) return number == 1;
        } else if (yyjson_is_str(value)) {
            const auto text = lowercase(string_value(value));
            if (text == "1" || text == "true" || text == "t" || text == "yes" ||
                text == "y" || text == "on") return true;
            if (text == "0" || text == "false" || text == "f" || text == "no" ||
                text == "n" || text == "off") return false;
        } else {
            add("bool_type", "Input should be a valid boolean", name, {}, value);
            return false;
        }
        add("bool_parsing", "Input should be a valid boolean, unable to interpret input", name, {}, value);
        return false;
    }

    bool valid() const { return yyjson_mut_arr_size(errors_) == 0; }
    void respond(evhttp_request* request) const { reply(request, 422, details_.serialize()); }
    yyjson_val* root = nullptr;

private:
    yyjson_mut_val* add(const char* type, const char* message, const char* field,
                        std::optional<std::size_t> index, yyjson_val* value) {
        auto* doc = details_.doc.get();
        auto* issue = yyjson_mut_arr_add_obj(doc, errors_);
        yyjson_mut_obj_add_str(doc, issue, "type", type);
        auto* location = yyjson_mut_obj_add_arr(doc, issue, "loc");
        yyjson_mut_arr_add_str(doc, location, "body");
        if (field) yyjson_mut_arr_add_str(doc, location, field);
        if (index) yyjson_mut_arr_add_uint(doc, location, *index);
        yyjson_mut_obj_add_str(doc, issue, "msg", message);
        if (value) yyjson_mut_obj_add_val(doc, issue, "input", yyjson_val_mut_copy(doc, value));
        else yyjson_mut_obj_add_null(doc, issue, "input");
        return issue;
    }

    void missing(const char* field, yyjson_val* value) {
        add("missing", "Field required", field, {}, value);
    }

    void string_error(const char* field, std::optional<std::size_t> index, yyjson_val* value) {
        add("string_type", "Input should be a valid string", field, index, value);
    }

    JsonDoc document_{nullptr, yyjson_doc_free};
    Json details_;
    yyjson_mut_val* errors_ = yyjson_mut_obj_add_arr(details_.doc.get(), details_.root, "detail");
};

void image_failure(evhttp_request* request, std::string_view message) {
    Json json;
    json.boolean("success", false);
    json.null("image");
    json.str("message", message);
    reply(request, 200, json.serialize());
}

bool valid_image_url(std::string_view url) {
    const std::string text(url);
    if (text.find('\0') != std::string::npos) return false;
    Uri uri(evhttp_uri_parse(text.c_str()), evhttp_uri_free);
    if (!uri || view(evhttp_uri_get_host(uri.get())).empty()) return false;
    const auto scheme = lowercase(view(evhttp_uri_get_scheme(uri.get())));
    return scheme == "http" || scheme == "https";
}

std::string_view image_error(std::string_view data) {
    if (data.empty()) return "无图片数据";
    if (data.size() % 4 != 0) return "解码失败: Incorrect padding";
    const auto padding = data.substr(data.size() - 2) == "==" ? 2u : (data.back() == '=' ? 1u : 0u);
    for (auto ch : data.substr(0, data.size() - padding)) {
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '+' || ch == '/'))
            return "解码失败: Only base64 data is allowed";
    }
    const auto bytes = data.size() / 4 * 3 - padding;
    if (bytes < 5 * 1024) return "解码失败: 图片过小（小于 5KB）";
    if (bytes > 30 * mib) return "解码失败: 图片过大";
    return {};
}

enum class Kind { stream, proxy, work, actress, top, image, image_dimensions };
struct Command {
    Kind kind;
    const char* event;
    const char* field;
    const char* callback;
    const char* timeout;
};
constexpr Command work{Kind::work, "work_merge_fetch", "serial_number", "work-merge-result",
    "work merge timed out waiting for browser extension"};
constexpr Command actress{Kind::actress, "minnano_actress_fetch", "actress_jp_name", "actress-fetch-result",
    "actress fetch timed out waiting for browser extension"};
constexpr Command top{Kind::top, "javtxt_top_actresses_fetch", nullptr, "top-actresses-result",
    "top actresses fetch timed out waiting for browser extension"};
constexpr Command image{Kind::image, "fetch_cover_image", "url", "cover-image-fetch-result", nullptr};
constexpr Command image_dimensions{Kind::image_dimensions, "fetch_image_dimensions", "url",
    "image-dimensions-result", "image dimensions timed out waiting for browser extension"};
constexpr const Command* commands[] = {&work, &actress, &top, &image, &image_dimensions};

struct Held {
    evhttp_request* request;
    Kind kind;
    std::string id;
    std::string argument;
    Clock::time_point deadline{};
};

struct Upstream {
    std::string host;
    std::string authority;
    std::string prefix;
    ev_uint16_t port = 80;
};

std::optional<std::string> environment(const char* name) {
#ifdef _MSC_VER
    char* value = nullptr;
    if (_dupenv_s(&value, nullptr, name) != 0) return std::nullopt;
    const std::unique_ptr<char, decltype(&std::free)> owned_value(value, std::free);
#else
    const char* value = std::getenv(name);
#endif
    if (!value) return std::nullopt;
    return std::string(value);
}

bool upstream_config(Upstream& config) {
    const auto url = environment("DARKEYE_MAIN_BASE_URL").value_or("http://127.0.0.1:56789");
    Uri uri(evhttp_uri_parse(url.c_str()), evhttp_uri_free);
    const auto scheme = uri ? lowercase(view(evhttp_uri_get_scheme(uri.get()))) : "";
    if (scheme != "http" ||
        view(evhttp_uri_get_host(uri.get())).empty() || evhttp_uri_get_userinfo(uri.get()) ||
        evhttp_uri_get_query(uri.get()) || evhttp_uri_get_fragment(uri.get())) return false;
    config.authority = evhttp_uri_get_host(uri.get());
    config.host = config.authority;
    if (config.host.front() == '[') config.host = config.host.substr(1, config.host.size() - 2);
    const int port = evhttp_uri_get_port(uri.get());
    if (port == 0 || port > 65535) return false;
    if (port > 0) {
        config.port = static_cast<ev_uint16_t>(port);
        config.authority += ':' + std::to_string(port);
    }
    config.prefix = view(evhttp_uri_get_path(uri.get()));
    while (!config.prefix.empty() && config.prefix.back() == '/') config.prefix.pop_back();
    return true;
}

class Bridge {
public:
    Bridge(event_base* base, Upstream upstream)
        : base_(base), upstream_(std::move(upstream)),
          dns_(evdns_base_new(base, 1), free_dns),
          http_(evhttp_new(base), evhttp_free), timer_(event_new(base, -1, EV_PERSIST, tick, this), event_free) {}

    ~Bridge() {
        for (const auto& proxy : proxies_) evhttp_connection_free(proxy.upstream);
        // The listener closes held requests and invokes their close callbacks.
        http_.reset();
    }

    bool start(ev_uint16_t port) {
        if (!http_ || !timer_) return false;
        evhttp_set_gencb(http_.get(), on_request, this);
        evhttp_set_allowed_methods(http_.get(), methods);
        evhttp_set_max_headers_size(http_.get(), 64 * 1024);
        evhttp_set_max_body_size(http_.get(), 42 * mib);
        evhttp_set_timeout(http_.get(), 160);
        const timeval interval{1, 0};
        if (event_add(timer_.get(), &interval) != 0) return false;
        return evhttp_bind_socket(http_.get(), "127.0.0.1", port) == 0;
    }

private:
    struct Proxy {
        Bridge* bridge;
        evhttp_connection* upstream;
        evhttp_connection* downstream;
        bool done = false;
    };

    static void free_dns(evdns_base* dns) { evdns_base_free(dns, 0); }

    static void on_request(evhttp_request* request, void* arg) {
        static_cast<Bridge*>(arg)->route(request);
    }

    static void on_close(evhttp_connection* connection, void* arg) {
        auto& bridge = *static_cast<Bridge*>(arg);
        const auto held = bridge.held_.find(connection);
        if (held == bridge.held_.end()) return;
        auto* request = held->second.request;
        bridge.held_.erase(held);
        for (auto& proxy : bridge.proxies_) {
            if (proxy.downstream == connection) proxy.downstream = nullptr;
        }
        // Libevent detaches unfinished requests on EOF before calling here.
        // The connection frees requests that are still attached.
        if (!evhttp_request_get_connection(request)) evhttp_request_free(request);
    }

    evhttp_connection* hold(Held state) {
        auto* connection = evhttp_request_get_connection(state.request);
        held_.emplace(connection, std::move(state));
        evhttp_connection_set_closecb(connection, on_close, this);
        return connection;
    }

    Held take(evhttp_connection* connection) {
        const auto found = held_.find(connection);
        auto result = std::move(found->second);
        held_.erase(found);
        evhttp_connection_set_closecb(connection, nullptr, nullptr);
        return result;
    }

    static bool disconnected(evhttp_connection* connection) {
        auto* bev = evhttp_connection_get_bufferevent(connection);
        // HTTP pauses reads while an asynchronous response is pending.
        // Peek without consuming pipelined input.
        char byte = 0;
        const auto count = recv(bufferevent_getfd(bev), &byte, 1, MSG_PEEK);
        if (count >= 0) return count == 0;
        const int code = EVUTIL_SOCKET_ERROR();
#ifdef _WIN32
        return code != WSAEWOULDBLOCK && code != WSAEINTR;
#else
        return code != EWOULDBLOCK && code != EAGAIN && code != EINTR;
#endif
    }

    static void tick(evutil_socket_t, short, void* arg) { static_cast<Bridge*>(arg)->maintain(); }

    void maintain() {
        const auto now = Clock::now();
        const bool heartbeat = now >= heartbeat_;
        if (heartbeat) heartbeat_ = now + 15s;
        for (auto it = held_.begin(); it != held_.end();) {
            const auto current = it++;
            auto* connection = current->first;
            auto& state = current->second;
            if (disconnected(connection)) {
                evhttp_connection_free(connection);
            } else if (state.kind == Kind::stream) {
                if (heartbeat) send_event(state.request, ": keepalive\n\n");
            } else if (state.kind != Kind::proxy && state.deadline <= now) {
                const auto expired = take(connection);
                if (expired.kind == Kind::image) {
                    image_failure(expired.request, "未在时限内返回图片");
                } else {
                    for (const auto* command : commands) {
                        if (expired.kind == command->kind) error(expired.request, 504, command->timeout);
                    }
                }
            }
        }
        for (auto it = proxies_.begin(); it != proxies_.end();) {
            if (it->done || !it->downstream) {
                evhttp_connection_free(it->upstream);
                it = proxies_.erase(it);
            } else {
                ++it;
            }
        }
    }

    static bool send_event(evhttp_request* request, std::string_view bytes) {
        auto* connection = evhttp_request_get_connection(request);
        auto* bev = evhttp_connection_get_bufferevent(connection);
        if (evbuffer_get_length(bufferevent_get_output(bev)) + bytes.size() > mib) {
            evhttp_connection_free(connection);
            return false;
        }
        Buffer chunk(evbuffer_new(), evbuffer_free);
        evbuffer_add(chunk.get(), bytes.data(), bytes.size());
        evhttp_send_reply_chunk(request, chunk.get());
        return true;
    }

    std::size_t broadcast(const Json& message) {
        const auto frame = "data: " + message.serialize() + "\n\n";
        std::size_t count = 0;
        for (auto it = held_.begin(); it != held_.end();) {
            const auto current = it++;
            if (current->second.kind == Kind::stream && send_event(current->second.request, frame)) ++count;
        }
        return count;
    }

    std::string request_id(bool compact) {
        unsigned char bytes[16];
        for (auto& byte : bytes) byte = static_cast<unsigned char>(random_());
        bytes[6] = (bytes[6] & 0x0f) | 0x40;
        bytes[8] = (bytes[8] & 0x3f) | 0x80;
        constexpr auto hex = "0123456789abcdef";
        std::string result;
        for (std::size_t i = 0; i < sizeof(bytes); ++i) {
            if (!compact && (i == 4 || i == 6 || i == 8 || i == 10)) result += '-';
            result += hex[bytes[i] >> 4];
            result += hex[bytes[i] & 15];
        }
        return result;
    }

    void dispatch(evhttp_request* request, const Command& command, std::string_view argument,
                  std::string_view minnano_url = {}) {
        const bool cover = command.kind == Kind::image;
        if (command.field && argument.empty())
            return error(request, 400, std::string(command.field) + " required");
        const auto id = request_id(cover);
        Json message;
        message.str("type", command.event);
        message.str("request_id", id);
        if (command.field) message.str(command.field, argument);
        if (!minnano_url.empty()) message.str("minnano_url", minnano_url);
        if (broadcast(message) == 0) {
            if (cover) return image_failure(request, "未检测到接口连接");
            return error(request, 503, no_extension);
        }
        const auto timeout = command.kind == Kind::image_dimensions ? 20s : (cover ? 30s : 120s);
        hold({request, command.kind, id, std::string(argument), Clock::now() + timeout});
    }

    void callback(evhttp_request* request, const Command& command) {
        BodyValidation validation(request);
        if (!validation.valid()) return validation.respond(request);
        using Type = BodyValidation::Type;
        validation.field("request_id", Type::string, true);
        const bool ok = validation.boolean("ok");
        const char* optional_string = nullptr;
        if (command.kind == Kind::work || command.kind == Kind::actress) optional_string = command.field;
        if (command.kind == Kind::image) optional_string = "content_base64";
        const char* data_field = command.kind == Kind::work ? "merged" : "data";
        if (command.kind == Kind::work || command.kind == Kind::actress)
            validation.field(data_field, Type::dictionary);
        if (command.kind == Kind::work) validation.field("per_site", Type::dictionary);
        if (command.kind == Kind::top) validation.field("names", Type::strings);
        validation.field("error", Type::nullable_string);
        if (optional_string) validation.field(optional_string, Type::nullable_string);
        if (!validation.valid()) return validation.respond(request);

        auto* body = validation.root;
        auto* width = yyjson_obj_get(body, "width");
        auto* height = yyjson_obj_get(body, "height");
        const auto valid_edge = [](yyjson_val* edge) {
            return yyjson_is_uint(edge) && yyjson_get_uint(edge) > 0 && yyjson_get_uint(edge) <= 2147483647;
        };
        if (command.kind == Kind::image_dimensions && ok && (!valid_edge(width) || !valid_edge(height)))
            return error(request, 400, "width and height must be positive integers");
        const auto id = trim_text(string_value(yyjson_obj_get(body, "request_id")));
        if (id.empty()) return error(request, 400, "request_id required");

        auto* string_field = optional_string ? yyjson_obj_get(body, optional_string) : nullptr;
        const auto value = trim_text(string_value(string_field));
        const auto failure = string_value(yyjson_obj_get(body, "error"));
        auto* data = yyjson_obj_get(body, data_field);
        auto* sites = yyjson_obj_get(body, "per_site");
        auto* names = yyjson_obj_get(body, "names");

        const auto found = std::find_if(held_.begin(), held_.end(), [&](const auto& item) {
            return item.second.kind == command.kind && item.second.id == id;
        });
        if (found == held_.end())
            return reply(request, 200, command.kind == Kind::image ? R"({"status":"success"})" : R"({"status":"ignored"})");

        const auto waiting = take(found->first);
        Json result;
        if (command.kind == Kind::image) {
            const auto message = ok ? image_error(value) : (failure.empty() ? "失败" : failure);
            if (!message.empty()) {
                image_failure(waiting.request, message);
            } else {
                // The validated Base64 alphabet can be written directly as a JSON string.
                constexpr std::string_view prefix = R"({"success":true,"image":")";
                constexpr std::string_view suffix = R"("})";
                Buffer buffer(evbuffer_new(), evbuffer_free);
                evbuffer_add(buffer.get(), prefix.data(), prefix.size());
                evbuffer_add(buffer.get(), value.data(), value.size());
                evbuffer_add(buffer.get(), suffix.data(), suffix.size());
                evhttp_add_header(evhttp_request_get_output_headers(waiting.request), "Content-Type", "application/json");
                evhttp_send_reply(waiting.request, 200, nullptr, buffer.get());
            }
        } else if (command.kind == Kind::image_dimensions) {
            result.boolean("success", ok);
            if (ok) {
                result.copy("width", width);
                result.copy("height", height);
            } else {
                result.str("message", failure.empty() ? "无法读取图片宽高" : failure);
            }
            reply(waiting.request, 200, result.serialize());
        } else {
            result.boolean("ok", ok);
            if (command.kind == Kind::work) {
                result.str(command.field, value);
                result.copy("data", data);
                if (yyjson_is_obj(sites)) result.copy("per_site", sites);
                else result.empty_container("per_site", false);
            } else if (command.kind == Kind::actress) {
                result.str(command.field, value.empty() ? std::string_view(waiting.argument) : value);
                result.copy("data", data);
            } else if (yyjson_is_arr(names)) {
                result.copy("names", names);
            } else {
                result.empty_container("names", true);
            }
            if (!failure.empty()) result.str("error", failure);
            reply(waiting.request, 200, result.serialize());
        }
        reply(request, 200, R"({"status":"success"})");
    }

    static void proxy_done(evhttp_request* response, void* arg) {
        auto& proxy = *static_cast<Proxy*>(arg);
        proxy.done = true;
        if (!proxy.downstream) return;
        auto* request = proxy.bridge->take(proxy.downstream).request;
        proxy.downstream = nullptr;
        const int status = response ? evhttp_request_get_response_code(response) : 0;
        if (status < 100 || status > 599) return error(request, 502, upstream_error);
        auto* headers = evhttp_request_get_output_headers(request);
        auto* source = evhttp_request_get_input_headers(response);
        copy_proxy_headers(headers, source);
        if (evhttp_request_get_command(request) == EVHTTP_REQ_HEAD) {
            const char* length = evhttp_find_header(source, "Content-Length");
            if (length) evhttp_add_header(headers, "Content-Length", length);
        }
        evhttp_send_reply(request, status, nullptr, evhttp_request_get_input_buffer(response));
    }

    void forward(evhttp_request* request, std::string_view path, std::string_view query) {
        auto* connection = evhttp_connection_base_new(base_, dns_.get(), upstream_.host.c_str(), upstream_.port);
        if (!connection) return error(request, 502, upstream_error);
        const timeval connect_timeout{5, 0};
        const timeval read_timeout{140, 0};
        const timeval write_timeout{20, 0};
        evhttp_connection_set_connect_timeout_tv(connection, &connect_timeout);
        evhttp_connection_set_read_timeout_tv(connection, &read_timeout);
        evhttp_connection_set_write_timeout_tv(connection, &write_timeout);
        evhttp_connection_set_max_body_size(connection, 42 * mib);
        proxies_.push_back({this, connection, nullptr});
        auto& proxy = proxies_.back();
        auto* outbound = evhttp_request_new(proxy_done, &proxy);
        if (!outbound) {
            proxy.done = true;
            return error(request, 502, upstream_error);
        }
        auto* headers = evhttp_request_get_output_headers(outbound);
        copy_proxy_headers(headers, evhttp_request_get_input_headers(request));
        evhttp_add_header(headers, "Host", upstream_.authority.c_str());
        evhttp_add_header(headers, "Connection", "close");
        auto* body = evhttp_request_get_input_buffer(request);
        const auto size = evbuffer_get_length(body);
        if (size) evhttp_add_header(headers, "Content-Length", std::to_string(size).c_str());
        evbuffer_add_buffer(evhttp_request_get_output_buffer(outbound), body);
        std::string target = upstream_.prefix;
        target += path;
        if (!query.empty()) {
            target += '?';
            target += query;
        }
        proxy.downstream = hold({request, Kind::proxy, {}, {}, {}});
        if (evhttp_make_request(connection, outbound, evhttp_request_get_command(request), target.c_str()) != 0 &&
            !proxy.done) proxy_done(nullptr, &proxy);
    }

    void route(evhttp_request* request) {
        const auto method = evhttp_request_get_command(request);
        const auto* uri = evhttp_request_get_evhttp_uri(request);
        if (!uri || evhttp_uri_get_host(uri)) return error(request, 400, "invalid request target");
        const auto raw_path = view(evhttp_uri_get_path(uri));
        const auto path = decoded(raw_path);
        const auto query = view(evhttp_uri_get_query(uri));
        auto* input = evhttp_request_get_input_headers(request);
        auto* output = evhttp_request_get_output_headers(request);
        const auto origin = header(input, "Origin");
        const auto requested_method = header(input, "Access-Control-Request-Method");
        if (!origin.empty()) {
            const bool preflight = method == EVHTTP_REQ_OPTIONS && !requested_method.empty();
            const bool echo = preflight || !header(input, "Cookie").empty();
            evhttp_add_header(output, "Access-Control-Allow-Origin", echo ? std::string(origin).c_str() : "*");
            evhttp_add_header(output, "Access-Control-Allow-Credentials", "true");
            if (echo) evhttp_add_header(output, "Vary", "Origin");
            if (preflight) {
                evhttp_add_header(output, "Access-Control-Allow-Methods", "DELETE, GET, HEAD, OPTIONS, PATCH, POST, PUT");
                evhttp_add_header(output, "Access-Control-Max-Age", "600");
                const auto headers = header(input, "Access-Control-Request-Headers");
                if (!headers.empty()) evhttp_add_header(output, "Access-Control-Allow-Headers", std::string(headers).c_str());
                const bool allowed = requested_method == "DELETE" || requested_method == "GET" ||
                    requested_method == "HEAD" || requested_method == "OPTIONS" || requested_method == "PATCH" ||
                    requested_method == "POST" || requested_method == "PUT";
                return reply(request, allowed ? 200 : 400, allowed ? "OK" : "Disallowed CORS method", "text/plain; charset=utf-8");
            }
        }
        if (path == "/events") {
            if (method != EVHTTP_REQ_GET) {
                evhttp_add_header(output, "Allow", "GET");
                return error(request, 405, "Method Not Allowed");
            }
            hold({request, Kind::stream, {}, {}, {}});
            evhttp_add_header(output, "Content-Type", "text/event-stream; charset=utf-8");
            evhttp_add_header(output, "Cache-Control", "no-cache");
            evhttp_send_reply_start(request, 200, nullptr);
            send_event(request, ": connected\n\n");
            return;
        }
        if (method == EVHTTP_REQ_GET || method == EVHTTP_REQ_HEAD) {
            constexpr auto html = "text/html; charset=utf-8";
            if (path == "/docs") return reply(request, 200, api_documents::swagger, html);
            if (path == "/docs/oauth2-redirect") return reply(request, 200, api_documents::swagger_oauth2_redirect, html);
            if (path == "/redoc") return reply(request, 200, api_documents::redoc, html);
            if (path == "/logo.svg") return reply(request, 200, api_documents::logo, "image/svg+xml");
            if (path == "/openapi.json") return reply(request, 200, api_documents::openapi);
        }
        if (path.compare(0, api.size(), api) != 0) return error(request, 404, "Not Found");
        const auto key = std::string_view(path).substr(api.size());
        if (method == EVHTTP_REQ_GET) {
            if (key == "health") return reply(request, 200, R"({"status":"ok","service":"Mosaic Bridge"})");
            if (key == "exist") {
                const bool extension_connected = std::any_of(held_.begin(), held_.end(), [](const auto& entry) {
                    return entry.second.kind == Kind::stream && !disconnected(entry.first);
                });
                evhttp_add_header(output, "Cache-Control", "no-store");
                Json result;
                result.boolean("ok", true);
                result.boolean("extension_connected", extension_connected);
                return reply(request, 200, result.serialize());
            }
            if (key == "top-actresses") return dispatch(request, top, {});
            for (const auto* command : {&work, &actress}) {
                const std::string_view prefix = command == &work ? "work/" : "actress/";
                if (key.compare(0, prefix.size(), prefix) != 0) continue;
                const auto argument = key.substr(prefix.size());
                if (argument.empty() || argument.find('/') != std::string_view::npos) continue;
                const auto minnano = command == &actress ? query_value(query, "minnano_url") : "";
                return dispatch(request, *command, trim_text(argument), trim_text(minnano));
            }
        }
        if (method == EVHTTP_REQ_POST) {
            for (const auto* command : commands) {
                if (key == command->callback) {
                    return callback(request, *command);
                }
            }
            if (key == "navigate" || key == "image" || key == "image-dimensions") {
                BodyValidation validation(request);
                if (!validation.valid()) return validation.respond(request);
                using Type = BodyValidation::Type;
                validation.field("url", Type::string, true);
                if (key == "navigate") {
                    validation.field("target", Type::string);
                    validation.field("context", Type::dictionary);
                }
                if (!validation.valid()) return validation.respond(request);
                auto* root = validation.root;
                const auto value = string_value(yyjson_obj_get(root, "url"));
                if (key != "navigate") {
                    const auto url = trim_text(value);
                    if (!valid_image_url(url)) return error(request, 400, "invalid url");
                    return dispatch(request, key == "image" ? image : image_dimensions, url);
                }
                auto* target = yyjson_obj_get(root, "target");
                auto* context = yyjson_obj_get(root, "context");
                Json message;
                message.str("type", "navigate");
                message.str("url", value);
                message.str("target", target ? string_value(target) : "new_tab");
                if (yyjson_is_obj(context)) message.copy("context", context);
                Json result;
                result.str("status", "success");
                result.number("count", broadcast(message));
                return reply(request, 200, result.serialize());
            }
        }
        forward(request, raw_path, query);
    }

    event_base* base_;
    Upstream upstream_;
    std::unique_ptr<evdns_base, decltype(&free_dns)> dns_;
    std::unique_ptr<evhttp, decltype(&evhttp_free)> http_;
    std::unique_ptr<event, decltype(&event_free)> timer_;
    std::unordered_map<evhttp_connection*, Held> held_;
    std::list<Proxy> proxies_;
    std::random_device random_;
    Clock::time_point heartbeat_ = Clock::now() + 15s;
};

int run() {
    const auto port_text = environment("MOSAIC_BRIDGE_PORT").value_or("56790");
    const auto* port_end = port_text.data() + port_text.size();
    unsigned port = 0;
    const auto parsed = std::from_chars(port_text.data(), port_end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != port_end || port == 0 || port > 65535) {
        std::fputs("MOSAIC_BRIDGE_PORT must be an integer between 1 and 65535.\n", stderr);
        return 1;
    }
    Upstream upstream;
    if (!upstream_config(upstream)) {
        std::fputs("DARKEYE_MAIN_BASE_URL must be a valid HTTP base URL.\n", stderr);
        return 1;
    }
    std::unique_ptr<event_base, decltype(&event_base_free)> base(event_base_new(), event_base_free);
    if (!base) {
        std::fputs("Could not initialize the Mosaic Bridge event loop.\n", stderr);
        return 1;
    }
    Bridge bridge(base.get(), std::move(upstream));
    if (!bridge.start(static_cast<ev_uint16_t>(port))) {
        std::fprintf(stderr, "Could not start Mosaic Bridge on 127.0.0.1:%u.\n", port);
        return 1;
    }
    std::fprintf(stderr, "Mosaic Bridge listening on http://127.0.0.1:%u\n", port);
#ifndef _WIN32
    auto stop = [](evutil_socket_t, short, void* arg) { event_base_loopbreak(static_cast<event_base*>(arg)); };
    std::unique_ptr<event, decltype(&event_free)> interrupt(evsignal_new(base.get(), SIGINT, stop, base.get()), event_free);
    std::unique_ptr<event, decltype(&event_free)> terminate(evsignal_new(base.get(), SIGTERM, stop, base.get()), event_free);
    if (!interrupt || !terminate || event_add(interrupt.get(), nullptr) || event_add(terminate.get(), nullptr)) return 1;
#endif
    if (event_base_dispatch(base.get()) < 0) {
        std::fputs("The Mosaic Bridge event loop failed.\n", stderr);
        return 1;
    }
    return 0;
}

#ifdef _WIN32
void pause_on_console_error() {
    DWORD process_id;
    DWORD input_mode;
    // A new Explorer console belongs to this process alone. A shared terminal
    // or redirected input must be able to receive the exit code immediately.
    if (GetConsoleProcessList(&process_id, 1) != 1 ||
        !GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &input_mode)) return;

    std::fputs("Press Enter to close this window...\n", stderr);
    int ch;
    do {
        ch = std::getchar();
    } while (ch != '\n' && ch != EOF);
}
#endif
} // namespace

int main() {
#ifdef _WIN32
    std::fputs("Starting Mosaic Bridge...\n", stderr);
    WSADATA winsock;
    const int winsock_error = WSAStartup(MAKEWORD(2, 2), &winsock);
    if (winsock_error != 0) {
        std::fprintf(stderr, "Could not initialize Winsock (error %d).\n", winsock_error);
        pause_on_console_error();
        return 1;
    }
    const int status = run();
    WSACleanup();
    if (status != 0) pause_on_console_error();
    return status;
#else
    std::signal(SIGPIPE, SIG_IGN);
    return run();
#endif
}
