#pragma once
#include <stddef.h>

class KnobText {
 public:
  void begin(char *buffer, size_t capacity);
  void move(int steps);
  bool press(); // true when Done is selected
  void draw(const char *title) const;

 private:
  char *text = nullptr;
  size_t capacity = 0, cursor = 0;
  int key = 0, page = 0;
};
