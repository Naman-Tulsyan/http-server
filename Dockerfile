FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    build-essential \ 
    gdb \
    strace \
    curl \
    vim \
    make \
    git \
    net-tools \
    iproute2 \
    procps \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

CMD ["/bin/bash"]

#build-essential: A package that includes the GNU Compiler Collection (GCC), make, and other essential tools for building software on Ubuntu.
#gdb: The GNU Debugger, a powerful tool for debugging applications.
#strace: A diagnostic tool that allows you to trace system calls and signals made by a program, useful for debugging and understanding program behavior.
#curl: A command-line tool for transferring data with URLs, often used for testing APIs and downloading files.
#vim: A popular text editor for editing code and configuration files.
#make: A build automation tool that automatically builds executable programs and libraries from source code by reading files called Makefiles.
#git: A distributed version control system used for tracking changes in source code during software development.
#net-tools: A collection of programs for controlling the network subsystem of the Linux kernel, including tools like ifconfig and netstat.
#iproute2: A collection of utilities for controlling and monitoring networking in Linux, including tools like ip and ss.





# To build docker image run the following command in the terminal:
# docker build -t http-server-dev .
# use this command only when you change something in the Dockerfile or want to rebuild the image from scratch.

