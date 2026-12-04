#include <stdio.h>

int main(void)
{
    int choice = -1;
    double a;
    double b;
    double result;

    printf("Simple Calculator\n");

    while (choice != 0)
    {
        printf("\n1) Add\n");
        printf("2) Subtract\n");
        printf("3) Multiply\n");
        printf("4) Divide\n");
        printf("0) Quit\n");

        printf("Choice: ");
        if (scanf("%d", &choice) != 1)
        {
            printf("Invalid choice\n");
            return (1);
        }

        if (choice < 0 || choice > 4)
        {
            printf("Invalid choice\n");
        }
        else if (choice == 0)
        {
            printf("Bye!\n");
        }
        else
        {
            printf("A: ");
            scanf("%lf", &a);

            printf("B: ");
            scanf("%lf", &b);

            if (choice == 1)
            {
                result = a + b;
                printf("Result: %g\n", result);
            }
            else if (choice == 2)
            {
                result = a - b;
                printf("Result: %g\n", result);
            }
            else if (choice == 3)
            {
                result = a * b;
                printf("Result: %g\n", result);
            }
            else if (choice == 4)
            {
                if (b == 0.0)
                {
                    printf("Error: division by zero\n");
                }
                else
                {
                    result = a / b;
                    printf("Result: %g\n", result);
                }
            }
        }
    }

    return (0);
}
