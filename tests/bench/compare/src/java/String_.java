public class String_ {
    public static void main(String[] args) {
        long t = System.nanoTime();
        long n = @N@; int m = @M@;
        String s = "Hello, World, again"; long total = 0;
        for (long i = 0; i < n; i++) { total = total + s.indexOf("o") + s.substring(3, 7).length() + s.length(); }
        String text = "";
        for (int i = 0; i < m; i++) text = text + "ab";
        total += text.length();
        t = (System.nanoTime() - t) / 1000;
        System.out.println(total); System.out.println("kernel_us=" + t);
    }
}
