FROM docker.io/library/debian:latest

WORKDIR /src

RUN apt-get update &&\
    apt-get install -y \
        fd-find fzf git make ripgrep wabt \
        lsb-release wget software-properties-common gnupg &&\
    wget -qO - https://apt.llvm.org/llvm.sh | bash -s -- all
