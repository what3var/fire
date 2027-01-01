import java.util.function.LongBinaryOperator;
public class Lambda_ {
    public static void main(String[] args) {
        long t = System.nanoTime();
        long n = @N@;
        LongBinaryOperator add = (a, b) -> a + b;
        long acc = 0;
        for (long i = 0; i < n; i++) acc = add.applyAsLong(acc, i);
        t = (System.nanoTime() - t) / 1000;
        System.out.println(acc); System.out.println("kernel_us=" + t);
    }
}
