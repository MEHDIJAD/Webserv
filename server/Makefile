NAME     := webserv
CXX      := c++
CXXFLAGS := -Wall -Wextra -Werror -std=c++98
INCLUDES := -I./include

SRCS :=  main.cpp \
		src/config/ConfigParser.cpp \
		src/server/Server.cpp \
		src/parser/HttpParser.cpp \
		src/router/Router.cpp \
		src/executor/Executor.cpp \
		src/response/ResponseBuilder.cpp \
		src/cgi/CGI.cpp

OBJS := $(SRCS:.cpp=.o)
DEPS := $(SRCS:.cpp=.d)

all: $(NAME)

$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(OBJS) -o $(NAME)
	@echo "\033[1;32m[BUILD]\033[0m $(NAME) ready"

%.o: %.cpp
	$(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

-include $(DEPS)

clean:
	rm -f $(OBJS) $(DEPS)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re
