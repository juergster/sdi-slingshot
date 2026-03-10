CXX := g++

FFMPEG_PREFIX := third_party/ffmpeg-build
FFMPEG_CFLAGS := -I$(FFMPEG_PREFIX)/include
FFMPEG_LIBS := $(FFMPEG_PREFIX)/lib/libavformat.a \
               $(FFMPEG_PREFIX)/lib/libavcodec.a \
               $(FFMPEG_PREFIX)/lib/libswscale.a \
               $(FFMPEG_PREFIX)/lib/libswresample.a \
               $(FFMPEG_PREFIX)/lib/libavutil.a

CXXFLAGS := -std=c++17 -Wall -Wextra -Wno-multichar -I./sdk/include $(FFMPEG_CFLAGS)
LDFLAGS := $(FFMPEG_LIBS) -lbz2 -lz -lm -latomic -ldl -lpthread

SRC := src/main.cpp src/decklink_output.cpp src/media_reader.cpp sdk/include/DeckLinkAPIDispatch.cpp
OUT := sdi-slingshot

all: $(OUT)

$(OUT): $(SRC) $(FFMPEG_LIBS)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(LDFLAGS)

clean:
	rm -f $(OUT)

.PHONY: all clean
