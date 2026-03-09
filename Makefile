CXX := clang++
CXXFLAGS := -std=c++17 -Wall -Wextra -I./sdk/include
LDFLAGS := -framework Foundation -framework AVFoundation -framework CoreMedia -framework CoreVideo -framework CoreFoundation -framework IOKit

SRC := src/main.cpp src/decklink_output.cpp src/media_reader.mm sdk/include/DeckLinkAPIDispatch.cpp
OUT := sdi-slingshot

all: $(OUT)

$(OUT): $(SRC)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(LDFLAGS)

clean:
	rm -f $(OUT)

.PHONY: all clean
