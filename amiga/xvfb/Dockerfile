FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends xvfb && rm -rf /var/lib/apt/lists/*
ENTRYPOINT ["Xvfb"]
