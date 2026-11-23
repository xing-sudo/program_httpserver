#include "http_utility.h"

#include <sys/stat.h>

#include <cctype>
#include <cstdio>
#include <fstream>
#include <unordered_map>
#include <algorithm>
#include <string_view>
// 状态码 -> 描述内容 映射
const std::unordered_map<int, std::string> _statu_msg = {
    {100, "Continue"},
    {101, "Switching Protocol"},
    {102, "Processing"},
    {103, "Early Hints"},
    {200, "OK"},
    {201, "Created"},
    {202, "Accepted"},
    {203, "Non-Authoritative Information"},
    {204, "No Content"},
    {205, "Reset Content"},
    {206, "Partial Content"},
    {207, "Multi-Status"},
    {208, "Already Reported"},
    {226, "IM Used"},
    {300, "Multiple Choice"},
    {301, "Moved Permanently"},
    {302, "Found"},
    {303, "See Other"},
    {304, "Not Modified"},
    {305, "Use Proxy"},
    {306, "unused"},
    {307, "Temporary Redirect"},
    {308, "Permanent Redirect"},
    {400, "Bad Request"},
    {401, "Unauthorized"},
    {402, "Payment Required"},
    {403, "Forbidden"},
    {404, "Not Found"},
    {405, "Method Not Allowed"},
    {406, "Not Acceptable"},
    {407, "Proxy Authentication Required"},
    {408, "Request Timeout"},
    {409, "Conflict"},
    {410, "Gone"},
    {411, "Length Required"},
    {412, "Precondition Failed"},
    {413, "Payload Too Large"},
    {414, "URI Too Long"},
    {415, "Unsupported Media Type"},
    {416, "Range Not Satisfiable"},
    {417, "Expectation Failed"},
    {418, "I'm a teapot"},
    {421, "Misdirected Request"},
    {422, "Unprocessable Entity"},
    {423, "Locked"},
    {424, "Failed Dependency"},
    {425, "Too Early"},
    {426, "Upgrade Required"},
    {428, "Precondition Required"},
    {429, "Too Many Requests"},
    {431, "Request Header Fields Too Large"},
    {451, "Unavailable For Legal Reasons"},
    {501, "Not Implemented"},
    {502, "Bad Gateway"},
    {503, "Service Unavailable"},
    {504, "Gateway Timeout"},
    {505, "HTTP Version Not Supported"},
    {506, "Variant Also Negotiates"},
    {507, "Insufficient Storage"},
    {508, "Loop Detected"},
    {510, "Not Extended"},
    {511, "Network Authentication Required"}};

// 后缀名 -> MIME类型 映射
const std::unordered_map<std::string, std::string> _mime_msg = {
    {".aac", "audio/aac"},
    {".abw", "application/x-abiword"},
    {".arc", "application/x-freearc"},
    {".avi", "video/x-msvideo"},
    {".azw", "application/vnd.amazon.ebook"},
    {".bin", "application/octet-stream"},
    {".bmp", "image/bmp"},
    {".bz", "application/x-bzip"},
    {".bz2", "application/x-bzip2"},
    {".csh", "application/x-csh"},
    {".css", "text/css"},
    {".csv", "text/csv"},
    {".doc", "application/msword"},
    {".docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
    {".eot", "application/vnd.ms-fontobject"},
    {".epub", "application/epub+zip"},
    {".gif", "image/gif"},
    {".htm", "text/html"},
    {".html", "text/html"},
    {".ico", "image/vnd.microsoft.icon"},
    {".ics", "text/calendar"},
    {".jar", "application/java-archive"},
    {".jpeg", "image/jpeg"},
    {".jpg", "image/jpeg"},
    {".js", "text/javascript"},
    {".json", "application/json"},
    {".jsonld", "application/ld+json"},
    {".mid", "audio/midi"},
    {".midi", "audio/x-midi"},
    {".mjs", "text/javascript"},
    {".mp3", "audio/mpeg"},
    {".mpeg", "video/mpeg"},
    {".mpkg", "application/vnd.apple.installer+xml"},
    {".odp", "application/vnd.oasis.opendocument.presentation"},
    {".ods", "application/vnd.oasis.opendocument.spreadsheet"},
    {".odt", "application/vnd.oasis.opendocument.text"},
    {".oga", "audio/ogg"},
    {".ogv", "video/ogg"},
    {".ogx", "application/ogg"},
    {".otf", "font/otf"},
    {".png", "image/png"},
    {".pdf", "application/pdf"},
    {".ppt", "application/vnd.ms-powerpoint"},
    {".pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
    {".rar", "application/x-rar-compressed"},
    {".rtf", "application/rtf"},
    {".sh", "application/x-sh"},
    {".svg", "image/svg+xml"},
    {".swf", "application/x-shockwave-flash"},
    {".tar", "application/x-tar"},
    {".tif", "image/tiff"},
    {".tiff", "image/tiff"},
    {".ttf", "font/ttf"},
    {".txt", "text/plain"},
    {".vsd", "application/vnd.visio"},
    {".wav", "audio/wav"},
    {".weba", "audio/webm"},
    {".webm", "video/webm"},
    {".webp", "image/webp"},
    {".woff", "font/woff"},
    {".woff2", "font/woff2"},
    {".xhtml", "application/xhtml+xml"},
    {".xls", "application/vnd.ms-excel"},
    {".xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
    {".xml", "application/xml"},
    {".xul", "application/vnd.mozilla.xul+xml"},
    {".zip", "application/zip"},
    {".3gp", "video/3gpp"},
    {".3g2", "video/3gpp2"},
    {".7z", "application/x-7z-compressed"}};

bool Util::ReadFile(const std::string &filename, std::string *buff)
{
    // 读取文件内容到buff
    std::ifstream ifs(filename, std::ios::binary);
    if (ifs.is_open() == false)
    {
        printf("open %s failed\n", filename.c_str());
        return false;
    }
    size_t fsize = 0;
    ifs.seekg(0, ifs.end); // 跳转到文件末尾
    fsize = ifs.tellg();   // 获取文件起始位置相对于当前位置的偏移量
    ifs.seekg(0, ifs.beg); // 跳转到开头
    buff->resize(fsize);
    ifs.read(&(*buff)[0], fsize);
    if (ifs.good() == false)
    {
        printf("read %s failed\n", filename.c_str());
        ifs.close();
        return false;
    }
    ifs.close();
    return true;
}

bool Util::WriteFile(const std::string &filename, const std::string &buff)
{
    // 将buff写入文件
    std::ofstream ofs(filename, std::ios::binary | std::ios::trunc);
    if (ofs.is_open() == false)
    {
        printf("open %s failed\n", filename.c_str());
        return false;
    }
    ofs.write(buff.c_str(), buff.size());
    if (ofs.good() == false)
    {
        printf("write %s failed\n", filename.c_str());
        ofs.close();
        return false;
    }
    ofs.close();
    return true;
}

std::string Util::UrlEncode(const std::string &url, bool convert)
{
    std::string res;
    for (auto &c : url)
    {
        // 当字符为._-~ 普通数字和字母时追加 isalnum（）用于判断字符是否是字母或者数字
        if (c == '.' || c == '_' || c == '~' || c == '-' || isalnum(c))
        {
            res += c;
            continue;
        }
        if (c == ' ' && convert == true)
        {
            res += '+';
            continue;
        }
        // 其余字符要编码成%HH形式，两位十六进制数
        char tmp[4] = {0};
        snprintf(tmp, 4, "%%%02X", (unsigned char)c); //%02X表示以2位十六进制数表示
        res += tmp;
    }
    return res;
}

char Util::HEXTOI(char c)
{
    // 将16进制字符转换为数字
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    else if (c >= 'a' && c <= 'z')
    {
        return c - 'a' + 10; //+10是因为a~f对应10~15
    }
    else if (c >= 'A' && c <= 'Z')
    {
        return c - 'A' + 10;
    }
    return -1;
}

std::string Util::UrlDecode(const std::string &url, bool convert)
{
    // 遇到%，则将紧随其后的两个字符转换为数字第一个左移4位+第二个
    std::string res;
    for (int i = 0; i < url.size(); i++)
    {
        if (url[i] == '+' && convert == true)
        {
            res += ' ';
            continue;
        }
        if (url[i] == '%' && (i + 2) < url.size())
        {
            char v1 = HEXTOI(url[i + 1]);
            char v2 = HEXTOI(url[i + 2]);
            char v = v1 * 16 + v2;
            res += v;
            i += 2;
            continue;
        }
        res += url[i];
    }
    return res;
}

std::string Util::StatusDesc(int status)
{
    auto it = _statu_msg.find(status);
    if (it != _statu_msg.end())
    {
        return it->second;
    }
    return "Unknow";
}

std::string Util::ExtMime(const std::string &filename)
{
    // 获取后缀再分割子串
    size_t pos = filename.find_last_of('.');
    if (pos == std::string::npos)
    {
        return "application/octet-stream";
    }
    std::string ext = filename.substr(pos);
    auto it = _mime_msg.find(ext);
    if (it == _mime_msg.end())
    {
        return "application/octet-stream";
    }
    return it->second;
}

bool Util::IsDir(const std::string &filename)
{
    struct stat st;
    int ret = stat(filename.c_str(), &st);
    if (ret < 0)
    {
        return false;
    }
    return S_ISDIR(st.st_mode);
}

bool Util::Isregular(const std::string &filename)
{
    struct stat st;
    int ret = stat(filename.c_str(), &st);
    if (ret < 0)
    {
        return false;
    }
    return S_ISREG(st.st_mode);
}

bool Util::ValidPath(const std::string &path)
{
    // ../算违规，利用深度进行合理性判断
    std::vector<std::string> subdir;
    Split(path, "/", &subdir);
    int level = 0;
    for (auto &s : subdir)
    {
        if (s == "..")
        {
            level--;
            if (level < 0)
                return false;
            continue;
        }
        level++;
    }
    return true;
}

size_t Util::Split(const std::string &src, const std::string &sep, std::vector<std::string> *arr)
{
    // 该函数按照分隔符sep将src分割成数组arr，并返回数组大小
    size_t offset = 0;
    while (offset < src.size())
    {
        size_t pos = src.find(sep, offset);
        if (pos == std::string::npos)
        {
            arr->push_back(src.substr(offset));
            return arr->size();
        }
        if (pos == offset)
        {
            offset = pos + sep.size();
            continue; // 跳过空字符串
        }
        arr->push_back(src.substr(offset, pos - offset));
        offset = pos + sep.size();
    }
    return arr->size();
}
std::string_view Util::findTheValidSubstr(std::string_view src)
{
    const auto begin = src.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
    {
        return {};
    }
    const auto end = src.find_last_not_of(" \t\r\n");
    return src.substr(begin, end - begin + 1);
}
bool Util::trimAllOWS(std::string &src)
{
    if (src.empty())
    {
        return false;
    }
    src.erase(std::remove_if(src.begin(), src.end(), [](char c)
                             { return c == ' ' || c == '\t'; }),
              src.end());
    return true;
}
bool Util::transferCase(std::string &src)
{
    if (src.empty())
    {
        return false;
    }
    const auto lower = [](char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
    };
    for(auto& e:src)
    {
        e=lower(e);
    }
    return true;
}
std::string_view Util::trimOwsOnBothEnd(std::string_view src)
{
    if(src.empty())
    {
        return "";
    }
    const auto begin = src.find_first_not_of(" \t");
    if(begin==std::string::npos)
    {
        return "";
    }
    const auto end=src.find_last_not_of(" \t");
    src=src.substr(begin,end-begin+1);
    return "";
}