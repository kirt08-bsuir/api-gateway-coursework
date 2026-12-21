FROM golang:1.27-alpine AS build
WORKDIR /src
COPY go.mod main.go ./
RUN CGO_ENABLED=0 go build -o /service .

FROM scratch
COPY --from=build /service /service
EXPOSE 8000
ENTRYPOINT ["/service"]