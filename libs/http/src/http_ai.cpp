#include "http_ai.h"

bool ChatRequest::parseJson(const HttpRequest &req, ChatRequest &chat)
{
    if ((!req.IsJsonContentType()))
    {
        ERR_LOG("chatRequest::parseJson this request is not a invalid ai request");
        return false;
    }
    const Json json = Json::parse(req._body, nullptr, false);
    if (json.is_discarded())
    {
        ERR_LOG("ChatRequest::parseJson: parse fail");
        return false;
    }
    if (!(json.is_object()))
    {
        ERR_LOG("ChatRequest::parseJson: parse fail");
        return false;
    }
    // handle message
    const auto message = json.find("messages");
    if (message == json.end())
    {
        ERR_LOG("ChatRequest::parseJson: parse fail");
        return false;
    }
    if (message->is_string())
    {
        std::string text = message->get<std::string>();
        if (text.empty())
        {
            ERR_LOG("ChatRequest::parseJson: parse fail");
            return false;
        }
        std::string user("user");
        chat.addMessage(std::move(user), std::move(text));
    }
    else if (message->is_array())
    {
        if (message->empty())
        {
            ERR_LOG("ChatRequest::parseJson: parse fail");
            return false;
        }
        for (const auto &item : *message)
        {
            if (!(item.is_object()))
            {
                ERR_LOG("ChatRequest::parseJson: parse fail");
                return false;
            }
            // 拿到json数组
            const auto role = item.find("role");
            const auto content = item.find("content");
            if (role == item.end() || !(role->is_string()))
            {
                ERR_LOG("ChatRequest::parseJson: parse fail");
                return false;
            }
            if (content == item.end() || !(content->is_string()))
            {
                ERR_LOG("ChatRequest::parseJson: parse fail");
                return false;
            }
            // 检查值的合法性
            std::string reqRole = role->get<std::string>();
            std::string reqContent = content->get<std::string>();
            if (reqRole.empty() || reqContent.empty())
            {
                ERR_LOG("ChatRequest::parseJson: parse fail");
                return false;
            }
            if (reqRole != "tool" && reqRole != "user" && reqRole != "assistant" && reqRole != "system")
            {
                ERR_LOG("ChatRequest::parseJson: parse invalid role");
                return false;
            }

            chat.addMessage(std::move(reqRole), std::move(reqContent));
        }
    }
    else
    {
        ERR_LOG("ChatRequest::parseJson: parse fail");
        return false;
    }
    // handle stream
    const auto stream = json.find("stream");
    if (stream != json.end())
    {
        if (!(stream->is_boolean()))
        {
            ERR_LOG("ChatRequest::parseJson: parse fail");
            return false;
        }
        chat.setStream(stream->get<bool>());
    }
    return true;
}
void ChatRequest::handlerAiReq(const HttpRequest &req, HttpResponse *rsp, DeepSeekClient &client)
{
    ChatRequest chatReq;
    if (!parseJson(req, chatReq))
    {
        DBG_LOG("handlerAiReq : this req is not a AI request");
        rsp->_status = 400;
        rsp->Setcontent("invalid chat request",
                        "text/plain; charset=utf-8");
        return;
    }

    DeepSeekResult res = client.sendChatReqAndGetRsp(chatReq);
    uint32_t httpStatusCode = res.httpStatus;
    if (httpStatusCode >= 400)
    {
        rsp->_status = httpStatusCode;
        rsp->Setcontent(res.errorContent);
        ERR_LOG("ChatRequest::handlerAiReq: chat request have error");
        return;
    }
    rsp->_status = httpStatusCode;
    rsp->Setcontent(res.body);
    DBG_LOG("ChatRequest::handlerAiReq: success to handle request");
    return;
}

Json DeepSeekClient::buildRequest(const ChatRequest &chat)
{
    Json body;
    body["model"] = model;
    body["stream"] = chat.getStream();
    body["messages"] = Json::array();

    for (const auto &message : chat.getMessage())
    {
        body["messages"].push_back({{"role", message.role}, {"content", message.content}});
    }
    return body;
}
bool DeepSeekClient::setApiKey()
{
    const char *value = getenv(API_KEY);
    if (value == nullptr || (*value) == '\0')
    {
        ERR_LOG("DeepSeekClient::setApiKey: invalid apikey");
        return false;
    }
    apiKey = value;
    return true;
}
size_t DeepSeekClient::WriteCallBack(char *ptr, size_t size, size_t count, void *userdata)
{
    auto *body = static_cast<std::string *>(userdata);
    body->append(ptr, size * count);
    return size * count;
}
DeepSeekResult DeepSeekClient::sendChatReqAndGetRsp(const ChatRequest &chat)
{
    // 构造请求
    Json req = buildRequest(chat);
    DeepSeekResult result;
    // 利用libcurl发请求
    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        result.httpStatus = 500;
        result.errorContent = "curl initialization fail";
        return result;
    }
    std::string reqBody = req.dump();
    std::string buf;
    // 设置url，请求头，Apikey
    struct curl_slist *headers = nullptr;
    char errorBuffer[CURL_ERROR_SIZE] = {};
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, ("Authorization: Bearer " + apiKey).c_str());

    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_URL, "https://api.deepseek.com/chat/completions");
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, reqBody.data());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(reqBody.size()));

    // 发送
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, DeepSeekClient::WriteCallBack);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 30000L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);
    const CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK)
    {
        // 错误处理
        if (errorBuffer[0] != '\0')
        {
            result.httpStatus = 502;
            result.errorContent = errorBuffer;
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
            return result;
        }
        result.httpStatus = 502;
        result.errorContent = curl_easy_strerror(res);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }

    long statusCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
    result.httpStatus = statusCode;
    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorContent = buf;
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    // 接收响应
    if (buf.empty())
    {
        result.httpStatus = 502;
        result.errorContent = "receive deepseek server rsp is empty";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: receive deepseek server rsp is empty");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    Json json = Json::parse(buf, nullptr, false);
    if (json.is_discarded())
    {
        result.httpStatus = 502;
        result.errorContent = "parse deepseek rsp json fail";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: parse deepseek rsp json fail");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    if (!(json.is_object()))
    {
        result.httpStatus = 502;
        result.errorContent = "parse deepseek rsp json fail";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: parse deepseek rsp json fail");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    const auto choices = json.find("choices");
    if (choices == json.end() || !(choices->is_array()) || choices->empty())
    {
        result.httpStatus = 502;
        result.errorContent = "deepseek rsp can not find the choices json";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: deepseek rsp can not find the choices json");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    const auto choice = (*choices)[0];
    const auto messages = choice.find("message");
    if (messages == choice.end() || messages->empty() || !(messages->is_object()))
    {
        result.httpStatus = 502;
        result.errorContent = "deepseek rsp can not find the message json";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: deepseek rsp can not find the message json");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    const auto content = messages->find("content");
    if (content == messages->end() || content->empty() || (!content->is_string()))
    {
        result.httpStatus = 502;
        result.errorContent = "deepseek rsp can not find the content json";
        ERR_LOG("DeepSeekClient::sendChatReqAndGetRsp: deepseek rsp can not find the content json");
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return result;
    }
    result.body = content->get<std::string>();
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return result;
}