CXX := clang++
CXXFLAGS := -std=c++17 -Wall -Wextra -I./sdk/include
LDFLAGS := -framework CoreFoundation -framework IOKit

SRC := src/main.cpp sdk/include/DeckLinkAPIDispatch.cpp
OUT := sdi-slingshot

all: $(OUT)

$(OUT): $(SRC)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(LDFLAGS)

clean:
	rm -f $(OUT)

.PHONY: all clean
