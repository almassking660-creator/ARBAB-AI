FROM ubuntu:24.04

RUN apt-get update && apt-get install -y \
    g++ cmake make libcurl4-openssl-dev nlohmann-json3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY main.cpp .

RUN g++ -std=c++17 -O2 main.cpp -o arbab -lcurl

CMD ["sh", "-c", "./arbab"]
