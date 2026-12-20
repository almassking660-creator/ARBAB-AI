
#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

size_t write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    size_t total = size * nmemb;
    static_cast<std::string*>(userp)->append(
        static_cast<char*>(contents), total
    );
    return total;
}

std::string make_response(int status, const std::string& body) {
    std::string result =
        "HTTP/1.1 " + std::to_string(status) +
        (status == 200 ? " OK" : " Error") + "\r\n";
    result += "Content-Type: application/json; charset=utf-8\r\n";
    result += "Access-Control-Allow-Origin: *\r\n";
    result += "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
    result += "Access-Control-Allow-Headers: Content-Type\r\n";
    result += "Connection: close\r\n";
    result += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    return result + body;
}

std::string ask_groq(const std::string& message) {
    const char* key = std::getenv("GROQ_API_KEY");

    if (!key || std::strlen(key) == 0)
        return json{{"status","error"},{"reply","کلید API تنظیم نشده است."}}.dump();

    CURL* curl = curl_easy_init();
    if (!curl)
        return json{{"status","error"},{"reply","خطا در راه‌اندازی اتصال."}}.dump();

    std::string answer;
    std::string auth = "Authorization: Bearer " + std::string(key);

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, auth.c_str());

    json payload = {
        {"model", "openai/gpt-oss-120b"},
        {"messages", json::array({
            {{"role","system"},{"content","You are ARBAB AI, a helpful assistant. Reply in the user's language."}},
            {{"role","user"},{"content",message}}
        })},
        {"temperature", 0.7},
        {"max_tokens", 1024}
    };

    std::string data = payload.dump();

    curl_easy_setopt(curl, CURLOPT_URL,
        "https://api.groq.com/openai/v1/chat/completions");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, data.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &answer);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK)
        return json{{"status","error"},{"reply",curl_easy_strerror(res)}}.dump();

    try {
        json result = json::parse(answer);

        if (http_code != 200) {
            std::string error = "خطای سرویس Groq";
            if (result.contains("error"))
                error = result["error"].value("message", error);
            return json{{"status","error"},{"reply",error}}.dump();
        }

        std::string reply =
            result["choices"][0]["message"]["content"].get<std::string>();

        return json{{"status","success"},{"reply",reply}}.dump();

    } catch (...) {
        return json{{"status","error"},{"reply","پاسخ نامعتبر از سرور هوش مصنوعی دریافت شد."}}.dump();
    }
}

int main() {
    const char* env_port = std::getenv("PORT");
    int port = env_port ? std::atoi(env_port) : 8080;
    curl_global_init(CURL_GLOBAL_DEFAULT);

    int server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        std::cerr << "Socket error\n";
        return 1;
    }

    int opt = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (::bind(server, (sockaddr*)&address, sizeof(address)) < 0) {
        std::cerr << "Port 8080 is busy or bind failed.\n";
        close(server);
        return 1;
    }

    listen(server, 10);

    std::cout << "========================\n";
    std::cout << "      ARBAB AI SERVER\n";
    std::cout << "========================\n";
    std::cout << "Server: 0.0.0.0\n";
    std::cout << "Status: ONLINE\n";

    while (true) {
        int client = accept(server, nullptr, nullptr);
        if (client < 0) continue;

        std::string request;
        char buffer[4096];
        size_t header_end = std::string::npos;
        size_t content_length = 0;

        while ((header_end = request.find("\r\n\r\n")) == std::string::npos) {
            int n = recv(client, buffer, sizeof(buffer), 0);
            if (n <= 0) break;
            request.append(buffer, n);
            if (request.size() > 32768) break;
        }

        std::string response;

        if (header_end != std::string::npos) {
            std::string headers = request.substr(0, header_end);
            std::string lower = headers;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                [](unsigned char c) { return std::tolower(c); });

            size_t pos = lower.find("content-length:");
            if (pos != std::string::npos) {
                pos += 15;
                while (pos < lower.size() && lower[pos] == ' ') pos++;
                content_length = std::strtoul(lower.c_str() + pos, nullptr, 10);
            }

            size_t body_start = header_end + 4;
            while (request.size() < body_start + content_length) {
                int n = recv(client, buffer, sizeof(buffer), 0);
                if (n <= 0) break;
                request.append(buffer, n);
            }

            std::string line = headers.substr(0, headers.find("\r\n"));

            if (line.find("OPTIONS ") == 0) {
                response = make_response(200, "{}");
            } else if (line.find("GET / ") == 0) {
                response = make_response(200,
                    json{{"name","ARBAB AI"},{"status","online"}}.dump());
            } else if (line.find("POST /chat ") == 0) {
                try {
                    std::string body = request.substr(body_start, content_length);
                    json input = json::parse(body);

                    if (!input.contains("message") ||
                        !input["message"].is_string()) {
                        response = make_response(400,
                            json{{"status","error"},{"reply","پیام معتبر نیست."}}.dump());
                    } else {
                        std::string message = input["message"].get<std::string>();

                        if (message.empty() || message.size() > 12000) {
                            response = make_response(400,
                                json{{"status","error"},{"reply","طول پیام نامعتبر است."}}.dump());
                        } else {
                            std::cout << "Message received.\n";
                            response = make_response(200, ask_groq(message));
                        }
                    }
                } catch (...) {
                    response = make_response(400,
                        json{{"status","error"},{"reply","JSON نامعتبر است."}}.dump());
                }
            } else {
                response = make_response(404,
                    json{{"status","error"},{"reply","مسیر پیدا نشد."}}.dump());
            }
        } else {
            response = make_response(400, "{}");
        }

        size_t sent = 0;
        while (sent < response.size()) {
            ssize_t n = send(client, response.data() + sent,
                             response.size() - sent, 0);
            if (n <= 0) break;
            sent += n;
        }

        close(client);
    }

    close(server);
    curl_global_cleanup();
    return 0;
}

