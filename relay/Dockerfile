# Lawnbreak relay for any machine with Docker:  docker run -p 8787:8787 -v lbrelay:/data <image>
# Put it behind HTTPS (Caddy, a tunnel, your NAS's reverse proxy): phones and modules connect with wss://.
FROM node:22-alpine
WORKDIR /app
COPY package.json package-lock.json ./
RUN npm ci --omit=dev
COPY src ./src
ENV PORT=8787 DATA_DIR=/data
VOLUME /data
EXPOSE 8787
USER node
CMD ["node", "src/node.js"]
