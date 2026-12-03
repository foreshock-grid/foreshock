#pragma once

#include <string>

namespace foreshock {

void append_json(std::string& out, double x);
void append_json(std::string& out, float x);
void append_display(std::string& out, double x);
std::string json_number(double x);
std::string json_number(float x);
std::string display_number(double x);

}
