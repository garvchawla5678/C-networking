FROM gcc:13-bookworm

WORKDIR /app

COPY . .

RUN gcc -std=gnu11 -Wall -Wextra -O2 \
    -o mastermind \
    main.c discovery.c player_list.c tcp.c reliable_udp.c game.c logger.c

CMD ["sleep", "infinity"]
