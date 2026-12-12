import java.util.ArrayList;
public class List_ {
    public static void main(String[] args) {
        long t = System.nanoTime();
        int n = @N@, rounds = @M@; long total = 0;
        for (int r = 0; r < rounds; r++) {
            ArrayList<Long> l = new ArrayList<>();
            for (long i = 0; i < n; i++) l.add(i);
            for (long v : l) total += v;
        }
        t = (System.nanoTime() - t) / 1000;
        System.out.println(total); System.out.println("kernel_us=" + t);
    }
}
