#pragma once

#include <string>
#include <vector>
#include <string_view>
#include <nlohmann/json.hpp>
#include <utility>
#include <curl/curl.h>
#include "http_request.h"
#include "http_response.h"
#include "logger.h"
#include "buffer.h"
using Json = nlohmann::json;

class DeepSeekClient;
struct ChatMessage
{
    std::string role;
    std::string content;
};
class ChatRequest
{
private:
    std::vector<ChatMessage> messages;
    bool stream = false;

public:
    static bool parseJson(const HttpRequest &req, ChatRequest &chat);
    static void handlerAiReq(const HttpRequest &req, HttpResponse *rsp, DeepSeekClient &client);

    inline const std::vector<ChatMessage> &getMessage() const
    {
        return messages;
    }
    inline bool getStream() const
    {
        return stream;
    }
    inline void addMessage(std::string role, std::string content)
    {
        messages.emplace_back(ChatMessage{std::move(role), std::move(content)});
    }
    inline void setStream(bool val)
    {
        stream = val;
    }
};
inline constexpr const char* API_KEY = "DEEPSEEK_API_KEY";
struct DeepSeekResult
{
    uint32_t httpStatus = 0;
    std::string body;
    std::string errorContent;
};

class DeepSeekClient
{
private:
    std::string model = "deepseek-flash";
    std::string apiKey;
private:
    Json buildRequest(const ChatRequest &chat);

    bool setApiKey();
    DeepSeekClient(){
        setApiKey();
    };
    ~DeepSeekClient()=default;
public:
    static size_t WriteCallBack(char *ptr, size_t size, size_t coount, void *userdata);
    DeepSeekClient& operator=(const DeepSeekClient& other)=delete;
    DeepSeekClient(DeepSeekClient& other)=delete; 
    static DeepSeekClient& ptr()
    {
        static DeepSeekClient instance;
        return instance;
    }
    DeepSeekResult sendChatReqAndGetRsp(const ChatRequest &req);
};

// server.Post("^/api/chat$",[&client](const HttpRequest& req,HttpResponse* rsp){
//  chatRequest::handleAiReq(req,rsp,client)})