CC ?= cc
CFLAGS ?= -O2 -Wall -Wno-misleading-indentation -Wno-unused-function
# Ban day du (cua so SDL3):   make
gk-keyfl-editor: gk_editor.c gk_gpu.h gk_model.h gk_edit.h gk_ui16.h gk_sky.h gk_plugin.h gk_plugin_api.h stb_image.h
	$(CC) $(CFLAGS) -DGK_SDL3 -pthread -o $@ $< $(shell pkg-config --cflags --libs sdl3) -lm -ldl
# Ban khong cua so (kiem thu, chup anh, nhung media): make headless && make test
headless: gk_editor.c gk_gpu.h gk_model.h gk_edit.h gk_ui16.h gk_sky.h gk_plugin.h gk_plugin_api.h stb_image.h
	$(CC) $(CFLAGS) -pthread -o gk-keyfl-editor-headless $< -lm -ldl
test: headless
	./gk-keyfl-editor-headless --selftest
# Plugin (C/C++): moi plugins/*.cpp hoac plugins/*.c thanh plugins/*.so   (make plugins)
CXX ?= c++
PLG_CPP := $(wildcard plugins/*.cpp)
PLG_C   := $(wildcard plugins/*.c)
PLG_SO  := $(PLG_CPP:.cpp=.so) $(PLG_C:.c=.so)
plugins/%.so: plugins/%.cpp gk_sdk.hpp gk_plugin_api.h
	$(CXX) -std=c++17 -O2 -Wall -Wextra -shared -fPIC -fvisibility=hidden -I. -o $@ $<
plugins/%.so: plugins/%.c gk_plugin_api.h
	$(CC) -O2 -Wall -shared -fPIC -I. -o $@ $<
plugins: $(PLG_SO)
# Kiem thu plugin khong can cua so: nap plugin, mo phong WASD / keo-tha
plugin-test: headless plugins
	./gk-keyfl-editor-headless --plugin-test plugins
clean:
	rm -f gk-keyfl-editor gk-keyfl-editor-headless plugins/*.so
.PHONY: headless test clean plugins plugin-test
