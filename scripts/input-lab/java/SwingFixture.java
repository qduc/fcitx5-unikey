import java.awt.BorderLayout;
import java.awt.event.InputMethodEvent;
import java.awt.event.InputMethodListener;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.text.AttributedCharacterIterator;
import java.util.ArrayList;
import java.util.Base64;
import java.util.List;
import java.util.Map;
import javax.swing.JFrame;
import javax.swing.JPanel;
import javax.swing.JTextArea;
import javax.swing.JTextField;
import javax.swing.SwingUtilities;
import javax.swing.text.JTextComponent;

public final class SwingFixture {
    private final JFrame frame = new JFrame("Vietnamese input lab");
    private final JTextField field = new JTextField(32);
    private final JTextArea area = new JTextArea(5, 32);
    private final Map<String, JTextComponent> fields = Map.of("field", field, "area", area);
    private final List<String> events = new ArrayList<>();
    private JTextComponent active = field;

    private SwingFixture() {
        for (JTextComponent component : fields.values()) {
            component.addInputMethodListener(new InputMethodListener() {
                @Override
                public void inputMethodTextChanged(InputMethodEvent event) {
                    events.add(event.getCommittedCharacterCount() + ":" + encode(text(event.getText())));
                }

                @Override
                public void caretPositionChanged(InputMethodEvent event) {}
            });
        }
        JPanel panel = new JPanel(new BorderLayout());
        panel.add(field, BorderLayout.NORTH);
        panel.add(area, BorderLayout.CENTER);
        frame.setContentPane(panel);
        frame.setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        frame.pack();
        frame.setVisible(true);
        field.requestFocusInWindow();
    }

    private static String text(AttributedCharacterIterator characters) {
        StringBuilder output = new StringBuilder();
        if (characters != null) {
            for (char ch = characters.first(); ch != AttributedCharacterIterator.DONE;
                    ch = characters.next()) {
                output.append(ch);
            }
        }
        return output.toString();
    }

    private static String encode(String value) {
        return Base64.getEncoder().encodeToString(value.getBytes(StandardCharsets.UTF_8));
    }

    private void prepare(String[] args) {
        active = fields.get(args[1]);
        active.requestFocusInWindow();
        active.setText(new String(Base64.getDecoder().decode(args[2]), StandardCharsets.UTF_8));
        active.setCaretPosition(Integer.parseInt(args[4]));
        active.moveCaretPosition(Integer.parseInt(args[3]));
        events.clear();
    }

    private void report() {
        var input = active.getInputMethodRequests();
        var committed = input.getCommittedText(0, input.getCommittedTextLength(), null);
        System.out.println(String.join("\t", "state", Boolean.toString(active.isFocusOwner()),
                encode(active.getText()), encode(text(committed)),
                Integer.toString(active.getCaret().getDot()), Integer.toString(active.getCaret().getMark()),
                String.join(",", events)));
    }

    public static void main(String[] args) throws Exception {
        SwingFixture[] fixture = new SwingFixture[1];
        SwingUtilities.invokeAndWait(() -> fixture[0] = new SwingFixture());
        System.out.println("ready");
        var reader = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
        for (String line; (line = reader.readLine()) != null;) {
            String[] fields = line.split("\t", -1);
            SwingUtilities.invokeAndWait(() -> {
                if (fields[0].equals("prepare")) {
                    fixture[0].prepare(fields);
                }
                fixture[0].report();
            });
        }
        SwingUtilities.invokeAndWait(fixture[0].frame::dispose);
    }
}
