def fatorial(n):
    if n <= 1:
        return 1
    return n * fatorial(n - 1)

x = fatorial(5)
x
fatorial(10)
