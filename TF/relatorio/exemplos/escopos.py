total = 100

def externa(p):
    def dobro(q):
        return q * 2
    total = dobro(p) + 1
    return total

externa(20)
total
