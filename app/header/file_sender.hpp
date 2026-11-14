#pragma once

#include "i_file_sender.hpp"
#include <string>

class FileSender : public IFileSender {
public:
    explicit FileSender(std::string upload_url = "http://127.0.0");
    bool send(const std::string& file) override;

private:
    std::string upload_url_;
};
